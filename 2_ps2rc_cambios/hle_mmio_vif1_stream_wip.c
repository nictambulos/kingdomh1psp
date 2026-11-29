/* hle_mmio.c - every guest access outside the 32 MB RAM window (src/hle/rt/r5900_rt.h slow path): RAM mirrors,
 * scratchpad, VU memory, EE hardware registers (timers, DMAC, INTC, GIF/VIF status) and GS privileged registers.
 *
 * Graphics are not emulated: DMA to VIF0/VIF1/GIF/IPU completes instantly and its data is dropped; the only DMA that
 * moves data is scratchpad <-> RAM (channels 8/9), which game code can use as a memcpy engine. Completion sets
 * D_STAT.CIS and raises the DMAC interrupt; it is delivered at the next safe point (not inside the register store).
 * Every register access is a safe point (fixed virtual-time charge), so hardware polling loops always progress.
 *
 * Which accesses get here: the host v0 harness traps every non-RAM address (ps2rc/pipeline/patch_rt_header.py "host");
 * the PSP build traps only in the functions of the trap set (tests/phase6psp/trapset.py: rtx_* / rmx_* accessors) -
 * everywhere else non-RAM addresses are masked into RAM, which is right for the scratchpad (aliased at guest RAM
 * 0x0000-0x3FFF, hle_spr == hle_ram) and the uncached/KSEG mirrors. hle_plat_note_mmio records who accessed hardware
 * (host profiling run -> the dynamic part of the trap set).
 */
#include <stdlib.h>
#include <string.h>
#include "hle.h"
#include "hle_prof.h"                          /* build 22: zones hle.dma, hle.memtrap */
#include "hle_fast.h"                          /* x_dma */

/* the game pack's GS back-end (pack src): it consumes the GIF packets the EE sends (direct GIF DMA and its chain),
   so the game's own drawing data reaches the PSP display instead of being dropped. Weak: absent for packs without a
   renderer. */
void hle_gs_gif_feed(const void *data, uint32_t bytes) __attribute__((weak));

uint32_t hle_gs_csr;
static uint32_t *eereg;                              /* 0x10000000-0x1000FFFF register file (32-bit view), 64 KB */
static uint8_t *vumem;                               /* 0x11000000-0x1100FFFF, 64 KB */
static uint64_t *gspriv;                             /* 0x12000000-0x12001FFF, 8 KB */
uint64_t hle_gs_priv_read(uint32_t off) { return gspriv && off < 0x2000u ? gspriv[off >> 3] : 0; }
static uint64_t timer_base[4];
static uint64_t dma_kicks[10], dma_qwords[10];
/* GIF PATH3 masking as a renderer's DMA queue may use it (VIF command 0x21): it writes VIF MSKPATH3(1) straight
   into the VIF1 FIFO, waits for GIF_STAT.M3P, kicks GIF DMA (data parks in the GIF FIFO: GIF_STAT.FQC != 0 is
   awaited), then kicks the VIF1 chain whose end lets PATH3 run again. Modelled with two flags. */
static int path3_masked, gif_fifo_parked;
static unsigned unknown_logged;
void hle_vsync_flag_update(void);

#define R(off) eereg[((off) & 0xFFFF) >> 2]
static const uint32_t chan_base[10] = {0x8000, 0x9000, 0xA000, 0xB000, 0xB400, 0xC000, 0xC400, 0xC800, 0xD000, 0xD400};
static const char *chan_name[10] = {"VIF0", "VIF1", "GIF", "fromIPU", "toIPU", "SIF0", "SIF1", "SIF2", "fromSPR", "toSPR"};

/* COP0 condition CPCOND0 (BC0F/BC0T DMA-completion polls in Sony libdma/libgraph and in renderers, translated
   by the current back-end as rt_cpcond0): every transfer is complete as soon as it starts; each poll is a safe point */
static int cpcond0(R5900Ctx *c)
{
    hle_stat_mmio++;
    if (c && !hle_in_intr) hle_safe_point(c, 50);
    return 1;
}

void hle_mmio_init(void)
{
    if (!eereg) {                                    /* big buffers: the hole on the PSP */
        eereg = hle_plat_big_alloc(0x10000);
        vumem = hle_plat_big_alloc(0x10000);
        gspriv = hle_plat_big_alloc(0x2000);
    }
    rt_cpcond0_hook = cpcond0;
    R(0xF520) = 0x1201;                              /* D_ENABLER: DMA enabled (ps2sdk default value) */
    R(0xF590) = 0x1201;
    R(0xE000) = 1;                                   /* D_CTRL.DMAE */
    hle_gs_csr = 0;
}

static int chan_of(uint32_t off)
{
    for (int i = 0; i < 10; i++) if (off >= chan_base[i] && off < chan_base[i] + 0x100) return i;
    return -1;
}

static uint32_t timer_count(int t)
{
    uint32_t mode = R(t * 0x800 + 0x10);
    static const uint32_t div[4] = {1, 16, 256, 9372};
    uint64_t bus = hle_vtime / 2;
    return (uint32_t)(((bus - timer_base[t]) / div[mode & 3]) & 0xFFFF);
}

static int timer_of(uint32_t off)
{
    if (off < 0x0800) return 0;
    if (off < 0x1000) return 1;
    if (off < 0x1800) return 2;
    return 3;
}

/* ------------------------------------------------------------------ scratchpad DMA (the only DMA that moves data)
   DMA addresses are physical, decoded like PCSX2 (pcsx2/Dmac.cpp dmaGetAddr / SPRdmaGetAddr): bit 31 (tag SPR flag)
   or 0x70000000 -> scratchpad; otherwise & 0x1FFFFFF0: RAM, 0x10000000-0x10003FFF = scratchpad without the flag,
   0x11000000-0x1100FFFF = VU memory. Anything else: logged, the quadword is skipped. */
static uint8_t *dma_qw(uint32_t addr)
{
    if ((addr & 0x80000000u) || (addr & 0x70000000u) == 0x70000000u) return hle_spr + (addr & 0x3FF0u);
    addr &= 0x1FFFFFF0u;
    if (addr < hle_ram_end) return hle_ram + addr;
    if (addr >= 0x10000000u && addr < 0x10004000u) return hle_spr + (addr & 0x3FF0u);
    if (addr >= 0x11000000u && addr < 0x11010000u) return vumem + (addr - 0x11000000u);
    static unsigned bad;
    if (bad++ < 32) LOG("DMA address %08x is not memory - quadword skipped\n", addr);
    return NULL;
}
/* x_dma=1: the same copies as runs - as many quadwords as stay contiguous on
   both sides (RAM below the end; the scratchpad up to its 16 KB wrap) go in one memcpy when source and destination do
   not overlap (the scratchpad may alias low RAM); everything else (SPR / VU / unmapped addresses, overlap, single
   quadwords) takes the per-quadword path. Build 29 on the PSP: 316,208 fromSPR kicks of ~62 quadwords, ~15-22 us each
   (profiler zone hle.dma) - one dma_qw() + memcpy call per quadword. */
static int x_dma_on(void)
{
    if (hle_x_dma < 0) hle_x_dma = hle_x_opt("dma", 1) != 0;   /* round 3a: default on */
    return hle_x_dma;
}

static uint32_t x_ram_run(uint32_t madr, uint8_t **p)    /* quadwords contiguous in RAM from madr (0: not RAM) */
{
    *p = NULL;
    if ((madr & 0x80000000u) || (madr & 0x70000000u) == 0x70000000u) return 0;
    uint32_t a = madr & 0x1FFFFFF0u;
    if (a >= hle_ram_end) return 0;
    *p = hle_ram + a;
    return (hle_ram_end - a) >> 4;
}

static void x_spr_copy(uint32_t sadr, uint32_t madr, uint32_t qwc, int to_spr)
{
    while (qwc) {
        uint8_t *ram;
        uint32_t n = x_ram_run(madr, &ram), s = sadr & 0x3FF0u, ns = (0x4000u - s) >> 4;
        if (n > ns) n = ns;
        if (n > qwc) n = qwc;
        uint8_t *spr = hle_spr + s;
        if (n > 1 && (ram + 16u * n <= spr || spr + 16u * n <= ram)) {
            if (to_spr) memcpy(spr, ram, 16u * n);
            else memcpy(ram, spr, 16u * n);
        } else {
            n = 1;
            uint8_t *q = dma_qw(madr);
            if (q) {
                if (to_spr) memcpy(spr, q, 16);
                else memcpy(q, spr, 16);
            }
        }
        sadr += 16u * n;
        madr += 16u * n;
        qwc -= n;
    }
}

static void spr_copy_to(uint32_t sadr, uint32_t madr, uint32_t qwc)        /* RAM -> SPR */
{
    if (x_dma_on()) { x_spr_copy(sadr, madr, qwc, 1); return; }
    for (uint32_t i = 0; i < qwc; i++) {
        uint8_t *src = dma_qw(madr + 16 * i);
        if (src) memcpy(hle_spr + ((sadr + 16 * i) & 0x3FF0u), src, 16);
    }
}
static void spr_copy_from(uint32_t sadr, uint32_t madr, uint32_t qwc)      /* SPR -> RAM */
{
    if (x_dma_on()) { x_spr_copy(sadr, madr, qwc, 0); return; }
    for (uint32_t i = 0; i < qwc; i++) {
        uint8_t *dst = dma_qw(madr + 16 * i);
        if (dst) memcpy(dst, hle_spr + ((sadr + 16 * i) & 0x3FF0u), 16);
    }
}

static uint64_t tagword(uint32_t a)
{
    uint64_t v = 0x70000000ull << 0;                 /* unreadable tag: id 7 (end) */
    uint8_t *p = dma_qw(a);
    if (p) memcpy(&v, p, 8);
    return v;
}

/* ------------------------------------------------------------------ VIF0 (VU0 uploads)
   A VIF0 source chain is followed and its VIF codes applied to the VU0 memories of the runtime: MPG -> rt_vu0_micro
   (what translated micro programs check), UNPACK -> rt_vu0_mem (what their LQ / ILW read). Everything else of VIF0
   (MSCAL & co.: VU0 micro mode runs only through VCALLMS) is skipped by its length. */
static uint8_t vif0_stream[65536];
static uint32_t vif0_cl = 1, vif0_wl = 1, vif0_logged;

static void vif0_unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint8_t *d, uint32_t avail, uint32_t *used)
{
    uint32_t vn = (cmd >> 2) & 3, vl = cmd & 3, usn = (imm >> 14) & 1, n = num ? num : 256;
    uint32_t ebits = 32u >> vl, comps = vn + 1;
    *used = 0;
    if ((cmd & 0x10) || (vn == 3 && vl == 3) || vif0_cl < vif0_wl) {
        if (vif0_logged++ < 8) LOG("VIF0: UNPACK %02x (mask / V4-5 / fill mode cl %u wl %u) not modelled\n", cmd,
                                   vif0_cl, vif0_wl);
        uint32_t m = vif0_cl < vif0_wl ? vif0_cl * (n / vif0_wl) + (n % vif0_wl < vif0_cl ? n % vif0_wl : vif0_cl) : n;
        *used = ((ebits * comps * m + 31) / 32) * 4;
        return;
    }
    uint32_t addr = imm & 0x3FF, bytes = ((ebits * comps * n + 31) / 32) * 4;
    if (bytes > avail) bytes = avail;
    uint32_t k = 0;
    for (uint32_t v = 0; v < n; v++) {
        uint32_t q = addr + (v / vif0_wl) * vif0_cl + v % vif0_wl;           /* CL >= WL: skipping write */
        uint32_t out[4];
        memcpy(out, rt_vu0_mem + ((q & 0xFF) << 4), 16);                   /* lanes not unpacked keep their value */
        for (uint32_t c = 0; c < comps; c++) {
            uint32_t x = 0;
            uint32_t eb = ebits / 8;
            if (k + eb > bytes) break;
            if (eb == 4) memcpy(&x, d + k, 4);
            else if (eb == 2) { uint16_t h; memcpy(&h, d + k, 2); x = usn ? h : (uint32_t)(int32_t)(int16_t)h; }
            else x = usn ? d[k] : (uint32_t)(int32_t)(int8_t)d[k];
            k += eb;
            out[c] = x;
        }
        if (comps == 1) out[1] = out[2] = out[3] = out[0];                     /* S-xx: x to every lane */
        memcpy(rt_vu0_mem + ((q & 0xFF) << 4), out, 16);
    }
    *used = ((ebits * comps * n + 31) / 32) * 4;
}

static void vif0_codes(const uint8_t *s, uint32_t len)
{
    uint32_t k = 0;
    if (vif0_logged < 8) LOG("VIF0: %u bytes of VIF codes\n", len);
    while (k + 4 <= len) {
        uint32_t code;
        memcpy(&code, s + k, 4);
        uint32_t cmd = (code >> 24) & 0x7F, num = (code >> 16) & 0xFF, imm = code & 0xFFFF;
        k += 4;
        if (cmd == 0x4A) {                           /* MPG: num (256 if 0) instructions at imm * 8 */
            uint32_t n = (num ? num : 256) * 8, at = (imm * 8) & 0xFFF;
            if (k + n > len) n = len - k;
            if (at + n > sizeof rt_vu0_micro) n = sizeof rt_vu0_micro - at;
            memcpy(rt_vu0_micro + at, s + k, n);
            if (at + n > rt_vu0_micro_len) rt_vu0_micro_len = at + n;
            if (vif0_logged++ < 8) LOG("VIF0: MPG %u instructions at %u -> micro memory %u bytes\n", num ? num : 256,
                                       at, rt_vu0_micro_len);
            k += (num ? num : 256) * 8;
        } else if (cmd == 0x01) {                    /* STCYCL */
            vif0_cl = imm & 0xFF;
            vif0_wl = (imm >> 8) & 0xFF;
            if (!vif0_wl) vif0_wl = vif0_cl ? vif0_cl : 1;        /* WL 0: not 256 - contiguous write (WL <= CL) */
            if (!vif0_cl) vif0_cl = vif0_wl;
        } else if (cmd == 0x30 || cmd == 0x31) {     /* STROW / STCOL */
            k += 16;
        } else if (cmd == 0x20) {                    /* STMASK */
            k += 4;
        } else if (cmd == 0x50 || cmd == 0x51) {     /* DIRECT / DIRECTHL (VIF1 only, length anyway; data at once) */
            k += 16 * (imm ? imm : 65536);
        } else if (cmd >= 0x60) {                    /* UNPACK */
            uint32_t used;
            vif0_unpack(cmd, num, imm, s + k, k < len ? len - k : 0, &used);
            k += used;
        }                                            /* NOP, OFFSET, BASE, ITOP, STMOD, MARK, FLUSH*, MSCAL*: no data */
    }
}

static void vif0_chain(uint32_t chcr, uint32_t tadr)
{
    uint32_t len = 0, cur = tadr;
    int end = 0, guard = 0;
    while (!end && guard++ < 4096) {
        uint64_t tag = tagword(cur);
        uint32_t n = (uint32_t)(tag & 0xFFFF), id = (uint32_t)(tag >> 28) & 7, addr = (uint32_t)(tag >> 32);
        uint32_t data;
        if (vif0_logged < 8) LOG("VIF0: tag at %08x = %016llx (qwc %u id %u addr %08x)\n", cur,
                                 (unsigned long long)tag, n, id, addr);
        {                                            /* the tag's upper 64 bits go to the VIF as codes (TTE): Kingdom
                                                        Hearts' 0x274c50 starts STCYCL / UNPACK there, its CHCR as seen
                                                        here does not show TTE (as ps2rc.vu.micro_gen extract_mpg) */
            (void)chcr;
            uint8_t *t = dma_qw(cur);
            if (t && len + 8 <= sizeof vif0_stream) { memcpy(vif0_stream + len, t + 8, 8); len += 8; }
        }
        switch (id) {
        case 0: data = addr; end = 1; break;                         /* REFE */
        case 1: data = cur + 16; cur = data + 16 * n; break;         /* CNT */
        case 2: data = cur + 16; cur = addr; break;                  /* NEXT */
        case 3: case 4: data = addr; cur += 16; break;               /* REF / REFS */
        default: data = cur + 16; end = 1; break;                    /* END (CALL / RET: as END) */
        }
        for (uint32_t i = 0; i < n && len + 16 <= sizeof vif0_stream; i++) {
            uint8_t *q = dma_qw(data + 16 * i);
            if (q) memcpy(vif0_stream + len, q, 16);
            else memset(vif0_stream + len, 0, 16);
            len += 16;
        }
        if ((tag >> 31) & 1 && (chcr & 0x80)) end = 1;              /* IRQ + TIE */
    }
    vif0_codes(vif0_stream, len);
}

/* ------------------------------------------------------------------ VIF1 (VU1 geometry)
   The VIF1 codes of every transfer are applied to the VU1 memories of the runtime: MPG -> rt_vu1_micro, UNPACK ->
   rt_vu1_mem (+ TOPS with FLG; double buffering BASE / OFFSET / TOPS / TOP swapped at each MSCAL / MSCNT), ITOP,
   DIRECT / DIRECTHL -> the pack's GS back-end (hle_gs_gif_feed, as GIF PATH2), MSCAL / MSCALF / MSCNT -> the pack's
   VU1 micro-program runner (hle_pack_vu1_mscal; without one they are only counted). UNPACK masks / modes and the fill
   write (CL < WL) are counted and logged, not modelled. */
#ifndef HLE_VIF1_MODEL
#define HLE_VIF1_MODEL 1         /* VIF1 model on (2026-11-27). The VIF reads a WORD stream: DIRECT / MPG data follow the
                                    code word at once, and TTE passes the tag's 2 upper words (no padding) - aligning
                                    them to quadwords desynchronised the stream after Kingdom Hearts' first DIRECT. */
#endif
void hle_pack_vu1_mscal(uint32_t addr, uint32_t top, uint32_t itop) __attribute__((weak));
static struct {
    uint32_t cl, wl, base, ofst, tops, top, itops, itop, dbf, mode, mask;
    uint32_t logged, mscal, mscal_addr[32], mscal_n[32], direct_qw, unpacks, masked, fill, mpg;
} vif1 = {1, 1};

static void vif1_unpack(uint32_t cmd, uint32_t num, uint32_t imm, const uint8_t *d, uint32_t avail, uint32_t *used)
{
    uint32_t vn = (cmd >> 2) & 3, vl = cmd & 3, usn = (imm >> 14) & 1, flg = (imm >> 15) & 1, n = num ? num : 256;
    uint32_t ebits = 32u >> vl, comps = vn + 1;
    vif1.unpacks++;
    if (vn == 3 && vl == 3) {                        /* V4-5: 16-bit RGBA5551 -> 4 lanes */
        ebits = 16; comps = 1;
    }
    uint32_t m = vif1.cl < vif1.wl ? vif1.cl * (n / vif1.wl) + (n % vif1.wl < vif1.cl ? n % vif1.wl : vif1.cl) : n;
    uint32_t bytes = ((ebits * comps * m + 31) / 32) * 4;
    *used = bytes;
    if (bytes > avail) bytes = avail;
    if (cmd & 0x10) vif1.masked++;
    if (vif1.cl < vif1.wl) {
        if (vif1.fill++ < 4) LOG("VIF1: UNPACK %02x in fill mode (cl %u < wl %u) not modelled\n", cmd, vif1.cl, vif1.wl);
        return;
    }
    uint32_t addr = (imm & 0x3FF) + (flg ? vif1.tops : 0), k = 0;
    for (uint32_t v = 0; v < n; v++) {
        uint32_t q = (addr + (v / vif1.wl) * vif1.cl + v % vif1.wl) & 0x3FF;
        uint32_t out[4];
        memcpy(out, rt_vu1_mem + (q << 4), 16);
        if (vn == 3 && vl == 3) {
            if (k + 2 > bytes) break;
            uint16_t h;
            memcpy(&h, d + k, 2);
            k += 2;
            out[0] = (h & 0x1F) << 3; out[1] = ((h >> 5) & 0x1F) << 3; out[2] = ((h >> 10) & 0x1F) << 3;
            out[3] = (h >> 15) << 7;
        } else {
            for (uint32_t c = 0; c < comps; c++) {
                uint32_t x = 0, eb = ebits / 8;
                if (k + eb > bytes) break;
                if (eb == 4) memcpy(&x, d + k, 4);
                else if (eb == 2) { uint16_t h; memcpy(&h, d + k, 2); x = usn ? h : (uint32_t)(int32_t)(int16_t)h; }
                else x = usn ? d[k] : (uint32_t)(int32_t)(int8_t)d[k];
                k += eb;
                out[c] = x;
            }
            if (comps == 1) out[1] = out[2] = out[3] = out[0];
        }
        memcpy(rt_vu1_mem + (q << 4), out, 16);
    }
}

static void vif1_mscal(uint32_t addr)
{
    vif1.mscal++;
    int i;
    for (i = 0; i < 32 && vif1.mscal_n[i] && vif1.mscal_addr[i] != addr; i++) {}
    if (i < 32) {
        if (!vif1.mscal_n[i] && vif1.logged++ < 64)
            LOG("VIF1: first MSCAL at VU1 %04x (micro memory %u bytes, top %u itop %u)\n", addr, rt_vu1_micro_len,
                vif1.tops, vif1.itops);
        vif1.mscal_addr[i] = addr;
        vif1.mscal_n[i]++;
    }
    vif1.top = vif1.tops;                            /* the program sees TOP / ITOP of this batch */
    vif1.itop = vif1.itops;
    if (hle_pack_vu1_mscal) hle_pack_vu1_mscal(addr, vif1.top, vif1.itop);
    if (vif1.dbf) { vif1.dbf = 0; vif1.tops = vif1.base; }                  /* double buffer: swap */
    else { vif1.dbf = 1; vif1.tops = vif1.base + vif1.ofst; }
}

/* The VIF1 reads a word stream that does not stop at DMA transfer boundaries: a command and its data may span
   transfers, and the chain of one kick can be longer than any buffer. vif1_feed is a state machine fed with the bytes
   as the DMA walks them: MPG data goes straight to rt_vu1_micro, DIRECT data to the GS back-end in whole quadwords,
   STMASK / UNPACK data is gathered (an UNPACK has at most 4096 bytes) and applied when complete. */
#define VIF1_GATHER_MAX 4096u
#ifndef VIF1_CONTINUE
#define VIF1_CONTINUE 0         /* 1: a command left incomplete by a transfer goes on in the next one (real VIF);
                                    0: dropped there (diagnostic: logged with the next transfer's first words) */
#endif
enum { VK_NONE, VK_MPG, VK_DIRECT, VK_GATHER, VK_SKIP };
static struct {
    uint8_t cb[4];                               /* the code word being read */
    uint32_t cn, code, kind, need, at, gn, dn;   /* need: data bytes still due; at: MPG byte; gn / dn: gathered */
    uint32_t peek, splits, kicks, tagid[8], last_id, last_n;   /* diagnostics */
    uint8_t g[VIF1_GATHER_MAX];
    uint64_t d[2048];                            /* DIRECT bytes not fed yet (aligned: the PSP traps on unaligned
                                                    64-bit loads; the pack's GIF parser keeps its state across calls) */
} vs;

static uint32_t vif1_unpack_size(uint32_t cmd, uint32_t num)      /* the data bytes of an UNPACK (as vif1_unpack) */
{
    uint32_t vn = (cmd >> 2) & 3, vl = cmd & 3, n = num ? num : 256, ebits = 32u >> vl, comps = vn + 1;
    if (vn == 3 && vl == 3) { ebits = 16; comps = 1; }
    uint32_t m = vif1.cl < vif1.wl ? vif1.cl * (n / vif1.wl) + (n % vif1.wl < vif1.cl ? n % vif1.wl : vif1.cl) : n;
    return ((ebits * comps * m + 31) / 32) * 4;
}

static void vif1_direct_flush(void)
{
    uint32_t b = vs.dn & ~15u;
    if (b && hle_gs_gif_feed) hle_gs_gif_feed(vs.d, b);
    if (vs.dn > b) memmove(vs.d, (uint8_t *)vs.d + b, vs.dn - b);
    vs.dn -= b;
}

static void vif1_cmd_end(void)
{
    uint32_t cmd = (vs.code >> 24) & 0x7F, num = (vs.code >> 16) & 0xFF, imm = vs.code & 0xFFFF;
    switch (vs.kind) {
    case VK_MPG:
        rt_vu1_micro_len = vs.at < sizeof rt_vu1_micro ? vs.at : sizeof rt_vu1_micro;
        /* the END of the LAST upload: Kingdom Hearts loads a program as 256 instructions at 0 + a variable part at
           2048, so [0, len) identifies it (a max would keep a longer previous tail) */
        if (vif1.mpg++ < 16) LOG("VIF1: MPG %u instructions at %u (micro memory %u bytes)\n", num ? num : 256,
                                 (imm * 8) & 0x3FFF, rt_vu1_micro_len);
        break;
    case VK_DIRECT: vif1_direct_flush(); break;
    case VK_GATHER:
        if (cmd == 0x20) memcpy(&vif1.mask, vs.g, 4);                                             /* STMASK */
        else { uint32_t used; vif1_unpack(cmd, num, imm, vs.g, vs.gn, &used); }                  /* UNPACK */
        break;
    default: break;
    }
    vs.kind = VK_NONE;
}

static void vif1_cmd_start(uint32_t code)
{
    uint32_t cmd = (code >> 24) & 0x7F, num = (code >> 16) & 0xFF, imm = code & 0xFFFF;
    vs.code = code;
    vs.kind = VK_NONE;
    vs.need = 0;
    vs.gn = 0;
    switch (cmd) {
    case 0x01:                                       /* STCYCL; WL 0 is not 256: contiguous write (WL <= CL), as PCSX2 */
        vif1.cl = imm & 0xFF;
        vif1.wl = (imm >> 8) & 0xFF;
        if (!vif1.wl) vif1.wl = vif1.cl ? vif1.cl : 1;
        if (!vif1.cl) vif1.cl = vif1.wl;
        break;
    case 0x02: vif1.ofst = imm & 0x3FF; vif1.dbf = 0; vif1.tops = vif1.base; break;              /* OFFSET */
    case 0x03: vif1.base = imm & 0x3FF; break;                                                    /* BASE */
    case 0x04: vif1.itops = imm & 0x3FF; break;                                                   /* ITOP */
    case 0x05: vif1.mode = imm & 3; break;                                                        /* STMOD */
    case 0x14: case 0x15: vif1_mscal(imm * 8); break;                                             /* MSCAL(F) */
    case 0x17: vif1_mscal(0xFFFFFFFFu); break;                                                    /* MSCNT */
    case 0x20: vs.kind = VK_GATHER; vs.need = 4; break;                                           /* STMASK */
    case 0x30: case 0x31: vs.kind = VK_SKIP; vs.need = 16; break;                                 /* STROW/STCOL */
    case 0x4A:                                                                                    /* MPG */
        vs.kind = VK_MPG;
        vs.need = (num ? num : 256) * 8;
        vs.at = (imm * 8) & 0x3FFF;
        break;
    case 0x50: case 0x51: {                                                                       /* DIRECT(HL) */
        uint32_t q = imm ? imm : 65536;
        vs.kind = VK_DIRECT;
        vs.need = 16 * q;
        vif1.direct_qw += q;
        break;
    }
    default:
        if (cmd >= 0x60) {                                                                        /* UNPACK */
            vs.need = vif1_unpack_size(cmd, num);
            vs.kind = vs.need <= VIF1_GATHER_MAX ? VK_GATHER : VK_SKIP;
        }                                            /* NOP, MARK, FLUSHE/FLUSH/FLUSHA, MSKPATH3: no data */
        break;
    }
    if (vs.kind != VK_NONE && !vs.need) vif1_cmd_end();
}

static void vif1_feed(const uint8_t *p, uint32_t n)
{
    if (vs.peek && n >= 4) {
        uint32_t w[4] = {0, 0, 0, 0};
        memcpy(w, p, n >= 16 ? 16 : n & ~3u);
        LOG("VIF1: ... the next transfer starts %08x %08x %08x %08x\n", w[0], w[1], w[2], w[3]);
        vs.peek = 0;
    }
    while (n) {
        if (vs.kind == VK_NONE) {                    /* a code word (it may be split too) */
            uint32_t t = 4 - vs.cn;
            if (t > n) t = n;
            memcpy(vs.cb + vs.cn, p, t);
            vs.cn += t; p += t; n -= t;
            if (vs.cn < 4) return;
            vs.cn = 0;
            uint32_t code;
            memcpy(&code, vs.cb, 4);
            vif1_cmd_start(code);
            continue;
        }
        uint32_t t = vs.need < n ? vs.need : n;
        switch (vs.kind) {
        case VK_MPG:
            if (vs.at < sizeof rt_vu1_micro) {
                uint32_t room = sizeof rt_vu1_micro - vs.at;
                memcpy(rt_vu1_micro + vs.at, p, t < room ? t : room);
            }
            vs.at += t;
            break;
        case VK_DIRECT:
            for (uint32_t o = 0; o < t;) {
                uint32_t c = t - o, room = sizeof vs.d - vs.dn;
                if (c > room) c = room;
                memcpy((uint8_t *)vs.d + vs.dn, p + o, c);
                vs.dn += c;
                o += c;
                if (vs.dn == sizeof vs.d) vif1_direct_flush();
            }
            break;
        case VK_GATHER: memcpy(vs.g + vs.gn, p, t); vs.gn += t; break;
        default: break;                              /* VK_SKIP */
        }
        p += t; n -= t; vs.need -= t;
        if (!vs.need) vif1_cmd_end();
    }
}

static void vif1_feed_qws(uint32_t addr, uint32_t n)                /* n quadwords from guest memory at addr */
{
    static const uint8_t zero[16];
    for (uint32_t i = 0; i < n;) {
        uint8_t *q = dma_qw(addr + 16 * i);
        if (!q) { vif1_feed(zero, 16); i++; continue; }
        uint32_t r = 1;
        while (i + r < n && dma_qw(addr + 16 * (i + r)) == q + 16 * r) r++;
        vif1_feed(q, 16 * r);
        i += r;
    }
}

static void vif1_transfer(uint32_t chcr, int mode, uint32_t madr, uint32_t qwc, uint32_t tadr, int apply)
{
    if (!apply || !(chcr & 1)) return;               /* DIR 0: VIF1 -> memory (not a code stream) */
    vs.kicks++;
    if (vs.kind != VK_NONE || vs.cn) {
        if (vs.splits++ < 24) {
            LOG("VIF1: transfer %u: the last one ended inside command %08x (%u bytes due, %u code bytes; last tag id "
                "%u qwc %u)%s\n", vs.kicks, vs.code, vs.need, vs.cn, vs.last_id, vs.last_n,
                VIF1_CONTINUE ? " - continued" : " - dropped");
            vs.peek = 1;
        }
        if (!VIF1_CONTINUE) {
            if (vs.kind == VK_MPG || vs.kind == VK_DIRECT || vs.kind == VK_GATHER) vif1_cmd_end();
            vs.kind = VK_NONE;
            vs.cn = 0;
            vs.dn = 0;
        }
    }
    if (mode == 0) {
        vif1_feed_qws(madr, qwc);
    } else if (mode == 1) {
        uint32_t cur = tadr, asr[2], sp = 0;      /* CALL / RET: the DMAC's 2-level address stack */
        int end = 0, guard = 0;
        while (!end && guard++ < 65536) {
            uint64_t tag = tagword(cur);
            uint32_t n = (uint32_t)(tag & 0xFFFF), id = (uint32_t)(tag >> 28) & 7, addr = (uint32_t)(tag >> 32);
            uint32_t data;
            if (chcr & 0x40) {                       /* TTE: the tag's upper 2 words go to the VIF as codes (PCSX2
                                                        vif1SetupTransfer: VIF1transfer(&tag + 2, 2)); the VIF reads a
                                                        word stream, nothing is aligned */
                uint8_t *t = dma_qw(cur);
                if (t) vif1_feed(t + 8, 8);
            }
            switch (id) {
            case 0: data = addr; end = 1; break;
            case 1: data = cur + 16; cur = data + 16 * n; break;
            case 2: data = cur + 16; cur = addr; break;
            case 3: case 4: data = addr; cur += 16; break;
            case 5:                                  /* CALL: data after the tag, push what follows it, go to addr */
                data = cur + 16;
                if (sp < 2) { asr[sp++] = data + 16 * n; cur = addr; } else end = 1;
                break;
            case 6:                                  /* RET: data after the tag, pop (empty stack: end) */
                data = cur + 16;
                if (sp) cur = asr[--sp]; else end = 1;
                break;
            default: data = cur + 16; end = 1; break;   /* END */
            }
            vs.tagid[id]++;
            vs.last_id = id;
            vs.last_n = n;
            vif1_feed_qws(data, n);
            if ((tag >> 31) & 1 && (chcr & 0x80)) end = 1;
        }
    }
    vif1_direct_flush();                             /* the whole quadwords of a DIRECT that goes on next transfer */
}

void hle_vif1_report(void);
void hle_vif1_report(void)
{
    LOG("VIF1: %u MSCAL, %u UNPACK (%u masked, %u fill mode), %u DIRECT qwords, %u MPG; entries:", vif1.mscal,
        vif1.unpacks, vif1.masked, vif1.fill, vif1.direct_qw, vif1.mpg);
    for (int i = 0; i < 32 && vif1.mscal_n[i]; i++) LOG(" %04x x%u", vif1.mscal_addr[i], vif1.mscal_n[i]);
    LOG("\n");
    LOG("VIF1: %u transfers, %u ended inside a command; tags REFE %u CNT %u NEXT %u REF %u REFS %u CALL %u RET %u END %u\n",
        vs.kicks, vs.splits, vs.tagid[0], vs.tagid[1], vs.tagid[2], vs.tagid[3], vs.tagid[4], vs.tagid[5], vs.tagid[6],
        vs.tagid[7]);
}

void hle_dma_kick(R5900Ctx *c, int ch)
{
    PZ_SCOPE(dma);
    (void)c;
    uint32_t b = chan_base[ch];
    uint32_t chcr = R(b), madr = R(b + 0x10), qwc = R(b + 0x20) & 0xFFFF, tadr = R(b + 0x30), sadr = R(b + 0x80);
    int mode = (chcr >> 2) & 3;
    dma_kicks[ch]++;
    VVLOG("DMA kick %s chcr %08x madr %08x qwc %x tadr %08x sadr %08x\n", chan_name[ch], chcr, madr, qwc, tadr, sadr);
    if (ch == 1 && dma_kicks[1] <= 16)               /* VIF1 (VU1 geometry): where the first transfers come from */
        LOG("DMA VIF1: kick %llu chcr %08x mode %d madr %08x qwc %u tadr %08x\n", (unsigned long long)dma_kicks[1],
            chcr, mode, madr, qwc, tadr);
    if (ch <= 2 && (dma_kicks[ch] & 65535) == 0)     /* periodic: no end report when a run does not exit cleanly */
        LOG("DMA: %s %llu kicks (%llu qw)\n", chan_name[ch], (unsigned long long)dma_kicks[ch],
            (unsigned long long)dma_qwords[ch]);
    if (HLE_VIF1_MODEL && ch == 1 && (dma_kicks[1] & 4095) == 0) hle_vif1_report();
    if (ch == 9) {                                   /* toSPR */
        if (mode == 0) {
            spr_copy_to(sadr, madr, qwc);
            dma_qwords[ch] += qwc;
            madr += 16 * qwc;
            sadr += 16 * qwc;
        } else if (mode == 1) {                      /* source chain */
            int guard = 0, end = 0;
            uint32_t spr = sadr;
            uint32_t retstk[2];
            int asp = 0;
            while (!end && guard++ < 100000) {
                uint32_t tadr_cur = tadr;
                uint64_t tag = tagword(tadr);
                uint32_t n = (uint32_t)(tag & 0xFFFF), id = (uint32_t)(tag >> 28) & 7, addr = (uint32_t)(tag >> 32);
                uint32_t data;
                switch (id) {
                case 0: data = addr; end = 1; break;                         /* refe */
                case 1: data = tadr + 16; tadr = data + 16 * n; break;       /* cnt */
                case 2: data = tadr + 16; tadr = addr; break;                /* next */
                case 3: case 4: data = addr; tadr += 16; break;              /* ref / refs */
                case 5: data = tadr + 16; if (asp < 2) retstk[asp++] = data + 16 * n; tadr = addr; break;   /* call */
                case 6: data = tadr + 16; if (asp) tadr = retstk[--asp]; else end = 1; break;              /* ret */
                default: data = tadr + 16; end = 1; break;                   /* end */
                }
                if (chcr & 0x40) {                                           /* TTE: the tag qword goes to SPR too */
                    uint8_t *tq = dma_qw(tadr_cur);
                    if (tq) memcpy(hle_spr + (spr & 0x3FF0u), tq, 16);
                    spr += 16;
                }
                spr_copy_to(spr, data, n);
                spr += 16 * n;
                dma_qwords[ch] += n;
                if ((tag >> 31) & 1 && (chcr & 0x80)) end = 1;               /* IRQ bit with TIE */
            }
            sadr = spr;
            R(b + 0x30) = tadr;
        } else {                                     /* interleave: TQWC qwords, then skip SQWC in memory (D_SQWC) */
            uint32_t sq = R(0xE030), tq = (sq >> 16) & 0xFF, skip = sq & 0xFF;
            if (!tq) tq = qwc;
            for (uint32_t left = qwc; left > 0;) {
                uint32_t n = left < tq ? left : tq;
                spr_copy_to(sadr, madr, n);
                sadr += 16 * n;
                madr += 16 * (n + skip);
                left -= n;
            }
            dma_qwords[ch] += qwc;
        }
    } else if (ch == 8) {                            /* fromSPR */
        if (mode == 0) {
            spr_copy_from(sadr, madr, qwc);
            dma_qwords[ch] += qwc;
            madr += 16 * qwc;
            sadr += 16 * qwc;
        } else if (mode == 2) {                      /* interleave: TQWC qwords, then skip SQWC in memory */
            uint32_t sq = R(0xE030), tq = (sq >> 16) & 0xFF, skip = sq & 0xFF;
            if (!tq) tq = qwc;
            for (uint32_t left = qwc; left > 0;) {
                uint32_t n = left < tq ? left : tq;
                spr_copy_from(sadr, madr, n);
                sadr += 16 * n;
                madr += 16 * (n + skip);
                left -= n;
            }
            dma_qwords[ch] += qwc;
        } else {                                     /* destination chain: tags come from SPR */
            int guard = 0, end = 0;
            uint32_t spr = sadr;
            while (!end && guard++ < 100000) {
                uint64_t tag;
                memcpy(&tag, hle_spr + (spr & (HLE_SPR_SIZE - 16)), 8);
                uint32_t n = (uint32_t)(tag & 0xFFFF), id = (uint32_t)(tag >> 28) & 7, addr = (uint32_t)(tag >> 32);
                spr += 16;
                spr_copy_from(spr, addr, n);
                spr += 16 * n;
                dma_qwords[ch] += n;
                if (id == 7) end = 1;
            }
            sadr = spr;
        }
    } else {
        /* VIF0/VIF1/GIF/IPU/SIF: graphics/MPEG/IOP data is otherwise dropped; the transfer completes immediately.
           GIF (ch 2) is handed to the pack's GS back-end so real game drawing data is not lost. */
        if (HLE_VIF1_MODEL && ch == 1) vif1_transfer(chcr, mode, madr, qwc, tadr, 1);   /* VU1 geometry, DIRECT */
        if (ch == 0) {                               /* VIF0: VU0 microcode (MPG) and data (UNPACK) uploads */
            static int kicks_logged;
            if (kicks_logged++ < 16)
                LOG("DMA VIF0: mode %u madr %08x qwc %u tadr %08x\n", mode, madr, qwc, tadr);
            if (mode == 1) vif0_chain(chcr, tadr);
            else if (mode == 0 && qwc) {             /* normal mode: qwc qwords of VIF codes at MADR */
                uint32_t len = 0;
                for (uint32_t i = 0; i < qwc && len + 16 <= sizeof vif0_stream; i++) {
                    uint8_t *q = dma_qw(madr + 16 * i);
                    if (q) memcpy(vif0_stream + len, q, 16); else memset(vif0_stream + len, 0, 16);
                    len += 16;
                }
                vif0_codes(vif0_stream, len);
            }
        }
        if (ch == 2 && hle_gs_gif_feed) {
            if (mode == 0) {                         /* normal: qwc qwords at MADR (bit 31: scratchpad) */
                if (madr & 0x80000000u) {
                    uint32_t so = madr & (HLE_SPR_SIZE - 16);
                    if (so + 16ull * qwc <= HLE_SPR_SIZE) hle_gs_gif_feed(hle_spr + so, 16u * qwc);
                } else {
                    uint32_t pa = madr & 0x1FFFFFF0u;
                    if (pa < hle_ram_end && (uint64_t)pa + 16ull * qwc <= hle_ram_end)
                        hle_gs_gif_feed(hle_ram + pa, 16u * qwc);
                }
            } else if (mode == 1) {                  /* source chain: each tag's data block is a GIF packet */
                int guard = 0, end = 0;
                uint32_t cur = tadr;
                while (!end && guard++ < 100000) {
                    uint64_t tag = tagword(cur);
                    uint32_t n = (uint32_t)(tag & 0xFFFF), id = (uint32_t)(tag >> 28) & 7, addr = (uint32_t)(tag >> 32);
                    uint32_t data;
                    switch (id) {
                    case 0: data = addr; end = 1; break;
                    case 1: data = cur + 16; cur = data + 16 * n; break;
                    case 2: data = cur + 16; cur = addr; break;
                    case 3: case 4: data = addr; cur += 16; break;
                    default: data = cur + 16; end = 1; break;
                    }
                    if (n) {
                        if (data & 0x80000000u) {            /* data in the scratchpad */
                            uint32_t so = data & (HLE_SPR_SIZE - 16);
                            if (so + 16ull * n <= HLE_SPR_SIZE) hle_gs_gif_feed(hle_spr + so, 16u * n);
                        } else {
                            uint32_t pa = data & 0x1FFFFFF0u;
                            if (pa < hle_ram_end && (uint64_t)pa + 16ull * n <= hle_ram_end)
                                hle_gs_gif_feed(hle_ram + pa, 16u * n);
                        }
                    }
                    if ((tag >> 31) & 1 && (chcr & 0x80)) end = 1;
                }
                R(b + 0x30) = cur;
            }
        }
        dma_qwords[ch] += qwc;
        madr += 16 * qwc;
        if (ch == 2 && path3_masked) gif_fifo_parked = 1;
        if (ch == 1) path3_masked = gif_fifo_parked = 0;
    }
    R(b) = chcr & ~0x100u;                           /* STR off */
    R(b + 0x10) = madr;
    R(b + 0x20) = 0;
    R(b + 0x80) = sadr;
    hle_dmac_raise(ch);
}

/* ------------------------------------------------------------------ EE register file */
static uint32_t eereg_read(uint32_t off)
{
    if (off < 0x2000) {                              /* timers */
        int t = timer_of(off);
        uint32_t r = off & 0x7FF;
        if (r == 0x00) return timer_count(t);
        return R(off);
    }
    switch (off) {
    case 0x3020:                                     /* GIF_STAT: no active path; M3P, FQC per the PATH3 model */
        return (path3_masked ? 2u : 0u) | (gif_fifo_parked ? 0x10000000u : 0u);
    case 0x3800: case 0x3C00: return 0;              /* VIF0/VIF1_STAT: idle, FIFO empty */
    case 0xE010: return hle_dmac_stat;               /* D_STAT */
    case 0xF000: return hle_intc_stat;               /* INTC_STAT */
    case 0xF010: return hle_intc_mask;               /* INTC_MASK */
    case 0xF520: return R(0xF590);                   /* D_ENABLER mirrors D_ENABLEW */
    case 0xF200: return R(0xF200) | 0x10000;              /* SIF_MSCOM: IOP side memory cycle completed */
    case 0xF210: return R(0xF210) | 0x20000;              /* SIF_SMCOM: SM side memory cycle completed */
    case 0xF220: return R(0xF220) | 0x30000;              /* SIF_MSFLG: MSCOM flag */
    case 0xF230: return R(0xF230) | 0x70000;              /* SIF_SMFLG: SMCOM flag */
    case 0xF240: return R(0xF240) | 0x100000;              /* SIF_CTRL: control register */
    default: return R(off);
    }
}

static void eereg_write(R5900Ctx *c, uint32_t off, uint32_t v)
{
    if (off < 0x2000) {
        int t = timer_of(off);
        if ((off & 0x7FF) == 0x00) {                 /* COUNT write: rebase */
            static const uint32_t div[4] = {1, 16, 256, 9372};
            uint32_t mode = R((off & ~0x7FFu) + 0x10);
            timer_base[t] = hle_vtime / 2 - (uint64_t)(v & 0xFFFF) * div[mode & 3];
            return;
        }
        R(off) = v;
        return;
    }
    switch (off) {
    case 0xE010:                                     /* D_STAT: CIS/BEIS/SIS write-1-to-clear, CIM/BEIM/SIM toggle */
        hle_dmac_stat = (hle_dmac_stat & ~(v & 0x0000E3FFu)) ^ (v & 0xE3FF0000u);
        hle_deliver_interrupts();
        return;
    case 0xF000:                                     /* INTC_STAT: write 1 to clear */
        hle_intc_stat &= ~v;
        return;
    case 0xF010:                                     /* INTC_MASK: write 1 to toggle */
        hle_intc_mask ^= v;
        hle_deliver_interrupts();
        return;
    case 0x3000:                                     /* GIF_CTRL: RST */
        if (v & 1) path3_masked = gif_fifo_parked = 0;
        return;
    }
    int ch = chan_of(off);
    R(off) = v;
    if (ch >= 0 && off == chan_base[ch] && (v & 0x100)) hle_dma_kick(c, ch);
}

static void unknown(const char *kind, uint32_t a, uint64_t v)
{
    if (unknown_logged++ < 200) LOG("MMIO %s to unmapped address %08x (value %llx)\n", kind, a, (unsigned long long)v);
}

/* host pointer for plain-memory regions (mirrors, scratchpad, VU memory); NULL for registers / unmapped */
/* build 24: what the slow memory path serves (the PSP profiler of build 23 measured ~3,300 hle_mem_* calls per
   main-loop iteration at ~2 us each): counted by address class, reported at the end (hle_mmio_report) */
uint64_t hle_memtrap_class[7];          /* 0 RAM above the end, 1 uncached mirror, 2 KSEG, 3 scratchpad, 4 VU mem,
                                           5 hardware register / other, 6 128-bit accesses */
static uint8_t *plain(uint32_t a, int size)
{
    uint32_t top = a >> 28;
    hle_memtrap_class[a < hle_ram_end ? 0 : (top == 2 || top == 3) ? 1 : (top >= 8 && top <= 0xB) ? 2
                      : (a >= 0x70000000u && a < 0x70000000u + HLE_SPR_SIZE) ? 3
                      : (a >= 0x11000000u && a < 0x11010000u) ? 4 : 5]++;
    if (size == 16) hle_memtrap_class[6]++;
    if (a < hle_ram_end && a + size <= hle_ram_end) return hle_ram + a;   /* (trap-set accessors: RAM above the end) */
    if (top == 2 || top == 3) {                      /* uncached / uncached-accelerated RAM mirrors */
        uint32_t p = a & 0x0FFFFFFFu;
        if (p + size <= hle_ram_end) return hle_ram + p;
        return NULL;
    }
    if (top == 8 || top == 9 || top == 0xA || top == 0xB) {   /* KSEG0/KSEG1 */
        uint32_t p = a & 0x1FFFFFFFu;
        if (p + size <= hle_ram_end) return hle_ram + p;
        return NULL;
    }
    if (a >= 0x70000000u && a + size <= 0x70000000u + HLE_SPR_SIZE) return hle_spr + (a - 0x70000000u);
    if (a >= 0x11000000u && a + size <= 0x11010000u) return vumem + (a - 0x11000000u);
    return NULL;
}

static uint64_t mem_read(R5900Ctx *c, uint32_t a, int size)
{
    uint8_t *p = plain(a, size);
    if (p) {
        uint64_t v = 0;
        memcpy(&v, p, size);
        return v;
    }
    hle_stat_mmio++;
    uint32_t pa = (a >> 28) >= 0xA ? a & 0x1FFFFFFFu : a;    /* KSEG1 hardware window */
    if (pa >= 0x10000000u && pa < 0x10010000u) {
        if (c && !hle_in_intr) hle_safe_point(c, 50);
        uint32_t off = pa & 0xFFFF;
        uint64_t v = eereg_read(off & ~3u);
        if (size == 8) v |= (uint64_t)eereg_read((off & ~3u) + 4) << 32;
        else v >>= 8 * (off & 3);
        VVLOG("MMIO read%d %08x -> %llx\n", size * 8, a, (unsigned long long)v);
        return size == 8 ? v : v & ((1ull << (size * 8)) - 1);
    }
    if (pa >= 0x12000000u && pa < 0x12002000u) {
        if (c && !hle_in_intr) hle_safe_point(c, 50);
        uint32_t off = pa & 0x1FFF;
        if ((off & ~7u) == 0x1000) {                 /* CSR: FIFO empty, events, field; ID/REV in the top bits */
            uint64_t v = (hle_gs_csr & 0x3FFFu) | 0x4000u | 0x551B0000u;
            return v >> (8 * (off & 7));
        }
        return gspriv[off >> 3] >> (8 * (off & 7));
    }
    if (pa >= 0x1FC00000u && pa < 0x20000000u) return 0;      /* BIOS ROM (not provided) */
    unknown("read", a, 0);
    return 0;
}

static void mem_write(R5900Ctx *c, uint32_t a, int size, uint64_t v)
{
    uint8_t *p = plain(a, size);
    if (p) { memcpy(p, &v, size); return; }
    hle_stat_mmio++;
    uint32_t pa = (a >> 28) >= 0xA ? a & 0x1FFFFFFFu : a;
    if (pa >= 0x10000000u && pa < 0x10010000u) {
        uint32_t off = pa & 0xFFFF;
        VVLOG("MMIO write%d %08x <- %llx\n", size * 8, a, (unsigned long long)v);
        if (size == 8) {
            eereg_write(c, off, (uint32_t)v);
            eereg_write(c, off + 4, (uint32_t)(v >> 32));
        } else if (size == 4) {
            eereg_write(c, off, (uint32_t)v);
        } else {                                     /* byte/halfword register store: merge into the word */
            uint32_t w = R(off & ~3u), sh = 8 * (off & 3), m = (size == 1 ? 0xFFu : 0xFFFFu) << sh;
            eereg_write(c, off & ~3u, (w & ~m) | (((uint32_t)v << sh) & m));
        }
        if (c && !hle_in_intr) hle_safe_point(c, 50);
        return;
    }
    if (pa >= 0x12000000u && pa < 0x12002000u) {
        uint32_t off = pa & 0x1FFF;
        if ((off & ~7u) == 0x1000) {                 /* CSR: write 1 clears SIGNAL/FINISH/HSINT/VSINT/EDWINT */
            hle_gs_csr &= ~((uint32_t)v & 0x1Fu);
            if (v & 0x200) LOG("GS CSR reset\n");
            return;
        }
        uint64_t old = gspriv[off >> 3];
        if (size == 8) gspriv[off >> 3] = v;
        else {
            uint64_t m = (size == 4 ? 0xFFFFFFFFull : size == 2 ? 0xFFFFull : 0xFFull) << (8 * (off & 7));
            gspriv[off >> 3] = (old & ~m) | ((v << (8 * (off & 7))) & m);
        }
        return;
    }
    if (pa >= 0x10000000u && pa < 0x11000000u) return;
    unknown("write", a, v);
}

/* the plain-memory cases a trap-set accessor sends here most often -
   the scratchpad (0x70000000-0x70003FFF) and the uncached RAM mirrors (0x2xxxxxxx / 0x3xxxxxxx) - are served first,
   before the profiler scope and the class counters (build 23 on the PSP-3000: ~2,700 such calls per main-loop
   iteration at ~0.7 us each through PZ_SCOPE + plain()). Same addresses and the same order as plain() (RAM below the
   end, mirrors, scratchpad); everything else - KSEG, VU memory, registers - takes the unchanged slow path below.
   Build 24 inlined this check into all 5,036 trap-set accessors instead (ps2rc/pipeline/patch_rt_header.py --alias
   inline): +284 KB of code and every zone slower; `--alias call` keeps one out-of-line call per access and lands here. */
uint32_t hle_memtrap_fast;              /* accesses served by fast_plain (reported with the classes) */
static inline uint8_t *fast_plain(uint32_t a, uint32_t size)
{
    if (a < hle_ram_end && a + size <= hle_ram_end) return hle_ram + a;
    if ((a >> 29) == 1u) {                               /* 0x2xxxxxxx / 0x3xxxxxxx: uncached RAM mirrors */
        uint32_t p = a & 0x0FFFFFFFu;
        return p + size <= hle_ram_end ? hle_ram + p : NULL;
    }
    uint32_t s = a - 0x70000000u;
    if (s < HLE_SPR_SIZE && s + size <= HLE_SPR_SIZE) return hle_spr + s;
    return NULL;
}

/* public entry points (the runtime header's slow path): plain memory first, else the register model; a hardware
   access is reported to the platform with the generated function that made it (trap-set profiling on the host) */
static __attribute__((noinline)) uint64_t mem_read_slow(R5900Ctx *c, uint32_t a, int size, void *ra)
{
    PZ_SCOPE(memtrap);
    uint8_t *p = plain(a, size);
    if (p) {
        uint64_t v = 0;
        memcpy(&v, p, size);
        return v;
    }
    hle_plat_note_mmio(ra, a);
    return mem_read(c, a, size);
}

uint64_t hle_mem_read(R5900Ctx *c, uint32_t a, int size)
{
    uint8_t *p = fast_plain(a, (uint32_t)size);
    if (__builtin_expect(p != NULL, 1)) {
        hle_memtrap_fast++;
        switch (size) {
        case 1: return *p;
        case 2: { uint16_t v; memcpy(&v, p, 2); return v; }
        case 4: { uint32_t v; memcpy(&v, p, 4); return v; }
        case 8: { uint64_t v; memcpy(&v, p, 8); return v; }
        default: { uint64_t v = 0; memcpy(&v, p, size); return v; }
        }
    }
    return mem_read_slow(c, a, size, __builtin_return_address(0));
}

static __attribute__((noinline)) void mem_write_slow(R5900Ctx *c, uint32_t a, int size, uint64_t v, void *ra)
{
    PZ_SCOPE(memtrap);
    uint8_t *p = plain(a, size);
    if (p) { memcpy(p, &v, size); return; }
    hle_plat_note_mmio(ra, a);
    mem_write(c, a, size, v);
}

void hle_mem_write(R5900Ctx *c, uint32_t a, int size, uint64_t v)
{
    uint8_t *p = fast_plain(a, (uint32_t)size);
    if (__builtin_expect(p != NULL, 1)) {
        hle_memtrap_fast++;
        switch (size) {
        case 1: *p = (uint8_t)v; return;
        case 2: { uint16_t w = (uint16_t)v; memcpy(p, &w, 2); return; }
        case 4: { uint32_t w = (uint32_t)v; memcpy(p, &w, 4); return; }
        case 8: memcpy(p, &v, 8); return;
        default: memcpy(p, &v, size); return;
        }
    }
    mem_write_slow(c, a, size, v, __builtin_return_address(0));
}

static __attribute__((noinline)) void mem_read128_slow(R5900Ctx *c, uint32_t a, R5900Reg128 *d, void *ra)
{
    PZ_SCOPE(memtrap);
    uint8_t *p = plain(a, 16);
    if (p) { memcpy(d, p, 16); return; }
    hle_plat_note_mmio(ra, a);
    d->d[0] = mem_read(c, a, 8);
    d->d[1] = mem_read(c, a + 8, 8);
}

void hle_mem_read128(R5900Ctx *c, uint32_t a, R5900Reg128 *d)
{
    uint8_t *p = fast_plain(a, 16);
    if (__builtin_expect(p != NULL, 1)) { hle_memtrap_fast++; memcpy(d, p, 16); return; }
    mem_read128_slow(c, a, d, __builtin_return_address(0));
}

static __attribute__((noinline)) void mem_write128_slow(R5900Ctx *c, uint32_t a, const R5900Reg128 *s, void *ra);

void hle_mem_write128(R5900Ctx *c, uint32_t a, const R5900Reg128 *s)
{
    uint8_t *p = fast_plain(a, 16);
    if (__builtin_expect(p != NULL, 1)) { hle_memtrap_fast++; memcpy(p, s, 16); return; }
    mem_write128_slow(c, a, s, __builtin_return_address(0));
}

static __attribute__((noinline)) void mem_write128_slow(R5900Ctx *c, uint32_t a, const R5900Reg128 *s, void *ra)
{
    PZ_SCOPE(memtrap);
    uint8_t *p = plain(a, 16);
    if (p) { memcpy(p, s, 16); return; }
    hle_plat_note_mmio(ra, a);
    hle_stat_mmio++;
    uint32_t pa = (a >> 28) >= 0xA ? a & 0x1FFFFFFFu : a;
    if (pa >= 0x10005000u && pa < 0x10006000u) {        /* VIF1 FIFO: only MSKPATH3 codes matter (PATH3 model) */
        for (int i = 0; i < 4; i++)
            if (((s->w[i] >> 24) & 0x7F) == 0x06) path3_masked = (s->w[i] >> 15) & 1;
        if (!path3_masked) gif_fifo_parked = 0;
        return;
    }
    if (pa >= 0x10004000u && pa < 0x10008000u) return;   /* VIF0/GIF/IPU FIFOs: graphics data dropped */
    mem_write(c, a, 8, s->d[0]);
    mem_write(c, a + 8, 8, s->d[1]);
}

void hle_mmio_report(void)
{
    LOG("slow memory path by class: RAM-above-end %llu, uncached mirror %llu, KSEG %llu, scratchpad %llu, VU mem %llu, "
        "register/other %llu (128-bit %llu)\n", (unsigned long long)hle_memtrap_class[0],
        (unsigned long long)hle_memtrap_class[1], (unsigned long long)hle_memtrap_class[2],
        (unsigned long long)hle_memtrap_class[3], (unsigned long long)hle_memtrap_class[4],
        (unsigned long long)hle_memtrap_class[5], (unsigned long long)hle_memtrap_class[6]);
    LOG("slow memory path: %u accesses served before the profiler scope (RAM above the end / mirrors / scratchpad, "
        "build 25)\n", (unsigned)hle_memtrap_fast);
    LOG("DMA kicks:");
    for (int i = 0; i < 10; i++)
        if (dma_kicks[i]) LOG(" %s %llu (%llu qw)", chan_name[i], (unsigned long long)dma_kicks[i],
                              (unsigned long long)dma_qwords[i]);
    LOG("\n");
}
