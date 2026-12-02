/* pack_main.c - Kingdom Hearts (Japan) SLPS-25105: the pack's side of the HLE interface (hle/core/hle.h).
 *
 * IOP services the game reaches through SIF RPC (sceSifCallRpc is HLE, hooks.def):
 *   0x80000900  DBCMAN (libdbc, DualShock 2 sockets), called by the game's sceDbc* at 0x264858-0x2651a0
 *   0x8000091b  DBCMAN second server (bound by sceDbcInit 0x2648b0)
 * The HLE answers every command at once with success; sceDbcInit checks the version (fno 0x963): (v >> 8) == 2.
 * Each command number is logged the first time it is seen, so new ones show up in session.log. */
#include <string.h>
#include "hle.h"

#define DBC_SEEN_MAX 64
static uint32_t dbc_seen[DBC_SEEN_MAX];
static int dbc_nseen;
static uint32_t dbc_calls;
#define DBC_MAX_SOCK 4
static uint32_t dbc_table, dbc_rec[DBC_MAX_SOCK][2], dbc_nsock, dbc_counter;
void dbc_update(void);
void gt_report(void);
void vu1_write_dumps(void);

/* ---- scripted input for automatic tests: umd0:/autopad.txt (next to the EBOOT), lines "frame buttons frames"
 * (decimal VBlank number, hex PS2 button bits active high - 0x0008 START, 0x2000 CIRCLE, 0x4000 CROSS, 0x0010 UP,
 * 0x0040 DOWN - and how many VBlanks to hold them). Without the file nothing changes (a player's run). */
#define AUTOPAD_MAX 64
static struct { uint32_t frame, buttons, len; int lx, ly; } autopad[AUTOPAD_MAX];   /* lx / ly: left stick, -1 = centre */
static int autopad_n = -1;
static uint32_t autopad_vbl;
uint32_t pack_dump_request;          /* hle_gs.c: dump the next presented frame once autopad_vbl reaches it */
uint32_t pack_autopad_vbl(void);
static uint16_t autopad_buttons(uint8_t st[4])
{
    if (autopad_n < 0) {
        autopad_n = 0;
        int h = hle_plat_open("umd0:/autopad.txt");
        int64_t sz = h >= 0 ? hle_plat_size(h) : -1;
        if (sz > 0 && sz < 4096) {
            char txt[4096];
            hle_plat_pread(h, 0, txt, (uint32_t)sz);
            txt[sz] = 0;
            for (char *p = txt; *p && autopad_n < AUTOPAD_MAX;) {
                unsigned f, b, l, x, y;
                int k = sscanf(p, "%u %x %u %x %x", &f, &b, &l, &x, &y);   /* optional: left stick x y (hex) */
                if (k >= 3) {
                    autopad[autopad_n].frame = f; autopad[autopad_n].buttons = b; autopad[autopad_n].len = l;
                    autopad[autopad_n].lx = k == 5 ? (int)(x & 0xFF) : -1;
                    autopad[autopad_n].ly = k == 5 ? (int)(y & 0xFF) : -1;
                    autopad_n++;
                }
                while (*p && *p != '\n') p++;
                if (*p) p++;
            }
            LOG("AUTOPAD: %d scripted presses from umd0:/autopad.txt\n", autopad_n);
        }
    }
    uint16_t b = 0;
    for (int i = 0; i < autopad_n; i++)
        if (autopad_vbl >= autopad[i].frame && autopad_vbl < autopad[i].frame + autopad[i].len) {
            if (autopad_vbl == autopad[i].frame) {
                LOG("AUTOPAD: VBlank %u press %04x\n", autopad_vbl, autopad[i].buttons);
                pack_dump_request = autopad_vbl + autopad[i].len + 40;   /* a frame dump once the game has reacted */
            }
            b |= (uint16_t)autopad[i].buttons;
            if (autopad[i].lx >= 0) { st[2] = (uint8_t)autopad[i].lx; st[3] = (uint8_t)autopad[i].ly; }
        }
    return b;
}
uint16_t hle_plat_pad_read(uint8_t sticks[4]);   /* hle_plat.h: PSP buttons as DS2 bits (active high), sticks */

static int dbc_server(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize, uint32_t recv,
                      uint32_t rsize)
{
    (void)c; (void)mode;
    dbc_calls++;
    int seen = 0;
    for (int i = 0; i < dbc_nseen; i++) if (dbc_seen[i] == fno) seen = 1;
    if (!seen && dbc_nseen < DBC_SEEN_MAX) {
        dbc_seen[dbc_nseen++] = fno;
        LOG("DBC_HLE: fno %08x send %08x/%u [%08x %08x %08x %08x] recv %08x/%u\n", fno, send, ssize,
            ssize >= 4 ? gw(send) : 0, ssize >= 8 ? gw(send + 4) : 0, ssize >= 12 ? gw(send + 8) : 0,
            ssize >= 16 ? gw(send + 12) : 0, recv, rsize);
    }
    /* the IOP side of DBCMAN, as the game's libdbc sees it (send == recv: read the request first):
     *   0x904 init: send[1] = the EE buffer the IOP DMAs a 64-byte connection table into (word per socket, 1 = pad)
     *   0x901 create socket: send+40 / send+44 = the socket's two 128-byte pad records; reply recv+36 = socket id
     *   0x903 (sceDbc status of a socket): reply recv+4 >= 0 */
    uint32_t f = fno & 0xFFFF, sock_id = 0;
    if (f == 0x904 && ssize >= 8) dbc_table = gw(send + 4);
    if (f == 0x901 && ssize >= 48 && dbc_nsock < DBC_MAX_SOCK) {
        sock_id = dbc_nsock;
        dbc_rec[dbc_nsock][0] = gw(send + 40);
        dbc_rec[dbc_nsock][1] = gw(send + 44);
        LOG("DBC_HLE: socket %u type %u/%u records %08x %08x\n", sock_id, gw(send), gw(send + 4),
            dbc_rec[dbc_nsock][0], dbc_rec[dbc_nsock][1]);
        dbc_nsock++;
    }
    if (recv && rsize) {
        memset(gptr(recv, rsize), 0, rsize);
        if (rsize >= 4) sw_(recv, f == 0x963 ? 0x0200u : 1u);              /* version 2.0 / success */
        if (f == 0x901 && rsize >= 40) sw_(recv + 36, sock_id);
        if (f == 0x91a && rsize >= 144) {                 /* button profile (fn_002651a0): count at +8, bytes at +12, */
            sw_(recv + 8, 4);                             /* result at +140. A DualShock 2: every button, analog and */
            sw_(recv + 12, 0xFFFFFFFFu);                  /* pressure bit set (the game checks a nibble == 15) */
            sw_(recv + 140, 0);
        }
    }
    if (f == 0x904 || f == 0x901) dbc_update();
    return 0;
}

/* every VBlank (and after init / socket creation): what DBCMAN's IOP thread would DMA to the EE - the connection
 * table (a DualShock 2 on every created socket) and the newest pad record of each socket (double buffer, counter at
 * +124; +4 status, +2 = data length, +28 = data: buttons active low (2 bytes), 4 sticks, 12 pressures) */
/* Movies are skipped the game's own way (no IPU / MPEG HLE: the player streams the whole movie and shows black):
   while dkmovie.x is loaded and the boot state machine plays it (state >= 13), START is pressed for 4 VBlanks every
   30 - the player's skip button. */
static int movie_task_running(void);
static uint16_t movie_skip_buttons(void)
{
    static uint32_t n;
    static int logged;
    /* a movie plays when dkmovie.x is loaded and its player task runs. Only the title's attract movie (boot states
       11-14) is skipped with START: in the game's own movies (after NEW GAME the boot state machine stays in state 3)
       START PAUSES the movie (verified 2026-11-27: "PAUSE" screen), so those play through (black, no IPU yet) */
    if (rc_overlay_current != 2 || !movie_task_running() || (int32_t)gw(0x2B8330u) < 11) { n = 0; return 0; }
    if (logged++ < 4) LOG("MOVIE_HLE: movie playing (boot state %u): START pressed to skip it\n", gw(0x2B8330u));
    return (n++ % 30) < 4 ? 0x0008 : 0;
}

void dbc_update(void)
{
    if (dbc_table) {
        uint32_t *t = gptr(dbc_table, 64);
        memset(t, 0, 64);
        for (uint32_t s = 0; s < dbc_nsock && s < 16; s++) t[s] = 1;
    }
    if (!dbc_nsock) return;
    uint8_t st[4] = {0x80, 0x80, 0x80, 0x80};
    uint16_t held = hle_plat_pad_read(st) | autopad_buttons(st) | movie_skip_buttons();
    uint16_t bits = (uint16_t)~held;
    dbc_counter++;
    for (uint32_t s = 0; s < dbc_nsock; s++) {
        uint32_t r = dbc_rec[s][dbc_counter & 1];
        if (!r) continue;
        uint8_t *p = gptr(r, 128);
        memset(p, 0, 128);
        p[0] = 1;                    /* pad state: fn_002656c8 returns it, the game wants 1 (else after 31 polls it
                                        sets "no controller" - the DUALSHOCK 2 warning screen) */
        p[2] = 18;                                                           /* data length */
        p[4] = 1;                    /* status word: scePad2Read (0x265500) returns -1 while it is 0 */
        uint8_t *d = p + 28;         /* scePad2 data: the game takes the buttons from d[0] | d[1] << 8 (active low) */
        d[0] = (uint8_t)bits; d[1] = (uint8_t)(bits >> 8);
        d[2] = st[0]; d[3] = st[1]; d[4] = st[2]; d[5] = st[3];
        for (int k = 0; k < 12; k++) {                                       /* pressures: 0xFF when held */
            static const uint16_t pm[12] = {0x20, 0x80, 0x10, 0x40, 0x1000, 0x2000, 0x4000, 0x8000, 0x04, 0x08,
                                            0x01, 0x02};
            d[6 + k] = (held & pm[k]) ? 0xFF : 0;
        }
        memcpy(p + 124, &dbc_counter, 4);
    }
}

/* ---- libcdvd reads. The core has no sceCdRead HLE (its disc path is fileio); the game reads its archive through
 * libcdvd. sceCdRead(lsn, sectors, buf, sceCdRMode *mode) at 0x266f98 builds {lsn, n, buf, mode} for
 * rpc 0x80000595 fno 1. Served synchronously from the disc map: the read is complete when it returns, so the
 * game's sceCdSync (HLE, never busy) sees it done. Only 2048-byte sectors (mode->datapattern 0) are expected. */
static uint32_t cd_reads, cd_sectors, cd_fails;

/* ---- raw code overlays (pack.toml [overlays] scheme "raw"): the *.x files the game's loader reads into 0xF20000.
 * PS2RC translated each one as unit ov<id> (id = position in overlays.files); a read of an overlay's first sector
 * into the window selects its translated code for the dispatcher. Keep this table in step with pack.toml. */
#define OV_LOAD 0x00F20000u
#define OV_END 0x00F80000u
static const struct { uint32_t lsn; const char *name; } ov_table[] = {
    {96804, "dktitle.x"}, {96787, "dkmovie.x"}, {551801, "xl_limit.x"}, {552993, "xs_dh_break.x"},
};
#define OV_N ((int)(sizeof ov_table / sizeof ov_table[0]))
rc_fn ov1_rc_lookup(uint32_t guest_addr) __attribute__((weak));
rc_fn ov2_rc_lookup(uint32_t guest_addr) __attribute__((weak));
rc_fn ov3_rc_lookup(uint32_t guest_addr) __attribute__((weak));
rc_fn ov4_rc_lookup(uint32_t guest_addr) __attribute__((weak));
static uint32_t ov_loads;

static void overlay_check(uint32_t lsn, uint32_t buf)
{
    if ((buf & 0x1FFFFFFFu) != OV_LOAD) return;
    for (int k = 0; k < OV_N; k++)
        if (ov_table[k].lsn == lsn) {
            rc_overlay_current = k + 1;
            ov_loads++;
            char ms[96];
            snprintf(ms, sizeof ms, "overlay %s loaded (id %d, %s)", ov_table[k].name, k + 1,
                     rc_overlay_lookup[k + 1] ? "translated" : "NOT translated");
            hle_milestone(ms);
            return;
        }
    LOG("OV_HLE: read lsn %u into the overlay window: not a known overlay (overlay %d stays selected)\n", lsn,
        rc_overlay_current);
}

static void overlay_init(void)
{
    rc_overlay_lookup[1] = ov1_rc_lookup;
    rc_overlay_lookup[2] = ov2_rc_lookup;
    rc_overlay_lookup[3] = ov3_rc_lookup;
    rc_overlay_lookup[4] = ov4_rc_lookup;
    rc_overlay_lo = OV_LOAD;
    rc_overlay_hi = OV_END;
    rc_overlay_current = 0;
    for (int k = 0; k < OV_N; k++)
        LOG("OV_HLE: overlay %d %s (lsn %u): %s\n", k + 1, ov_table[k].name, ov_table[k].lsn,
            rc_overlay_lookup[k + 1] ? "translated" : "missing");
    hle_set_vcallms_mode(VCALLMS_HLE);                 /* VU0 micro programs: hle_pack_vcallms below */
}

/* ---- VU0 micro programs (VCALLMS). The microcode is translated to C on the user's PC by ps2rc.vu.micro_gen
 * (3_scripts/vu0/gen_vu0.ps1 -> src/gen_kh_vu0.c in the build copy of the pack, never in the repository: it is
 * derived from the game). Program 1: the VIF0 chain at 0x274c50 (904 bytes, uploaded after NEW GAME), entry 0 =
 * rotation vf1 -> matrix rows vf26 / vf27 / vf28 (fn_163d5c). The uploaded microcode (VIF0 MPG -> rt_vu0_micro)
 * must be the translated one: anything else stops with the VCALLMS fatal instead of running wrong code. */
int kh_vu0(R5900Ctx *c, uint32_t addr) __attribute__((weak));
int kh_vu0_is_code(const void *code, uint32_t nbytes) __attribute__((weak));

void hle_pack_vcallms(R5900Ctx *c, uint32_t pc, uint32_t addr)
{
    static uint32_t calls;
    if (kh_vu0 && kh_vu0_is_code(rt_vu0_micro, rt_vu0_micro_len) && kh_vu0(c, addr) == 0) {
        if (calls++ < 4) {
            float r[3][3];
            for (int i = 0; i < 3; i++) memcpy(r[i], c->vu0.vf[26 + i].w, 12);
            float n0 = r[0][0] * r[0][0] + r[0][1] * r[0][1] + r[0][2] * r[0][2];
            float n1 = r[1][0] * r[1][0] + r[1][1] * r[1][1] + r[1][2] * r[1][2];
            float n2 = r[2][0] * r[2][0] + r[2][1] * r[2][1] + r[2][2] * r[2][2];
            float in[3];
            memcpy(in, c->vu0.vf[1].w, 12);
            LOG("VU0_HLE: VCALLMS %04x at %08x (in %.4f %.4f %.4f): rows |%.4f| |%.4f| |%.4f| (rotation: 1)\n", addr, pc,
                in[0], in[1], in[2], n0, n1, n2);
        }
        return;
    }
    LOG("VU0_HLE: VCALLMS %04x at %08x: microcode loaded (%u bytes) is not a translated program%s\n", addr, pc,
        rt_vu0_micro_len, kh_vu0 ? "" : " (src/gen_kh_vu0.c missing: run 3_scripts/vu0/gen_vu0.ps1)");
    rt_fatal(c, "vcallms", pc, addr);
}

HLE_SCE(sceCdRead)
{
    uint32_t lsn = ARG(0), n = ARG(1), buf = ARG(2), mode = ARG(3);
    uint32_t pattern = mode ? (gw(mode) >> 16) & 0xFF : 0;     /* trycount, spindlctrl, datapattern, pad */
    cd_reads++;
    if (pattern != 0) LOG("CD_HLE: sceCdRead lsn %u n %u: datapattern %u (only 2048-byte sectors served)\n", lsn, n,
                          pattern);
    if (!n || hle_disc_read_lsn(lsn, n, gptr(buf, n * 2048u)) != 0) {
        cd_fails++;
        LOG("CD_HLE: sceCdRead lsn %u n %u -> %08x FAILED (outside the mapped files)\n", lsn, n, buf);
        RET(0);
        return;
    }
    cd_sectors += n;
    if (cd_reads <= 64) LOG("CD_HLE: sceCdRead lsn %u n %u -> %08x (%s)\n", lsn, n, buf, hle_disc_name_of_lsn(lsn));
    overlay_check(lsn, buf);
    RET(1);
}

/* N-commands still sent by the game's own libcdvd (status queries): answered with 0, logged once each */
static int cd_ncmd_server(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize, uint32_t recv,
                          uint32_t rsize)
{
    static uint32_t seen;
    (void)c; (void)mode; (void)send;
    if (fno < 32 && !(seen & (1u << fno))) {
        seen |= 1u << fno;
        LOG("CD_HLE: ncmd fno %u send %u recv %u -> 0\n", fno, ssize, rsize);
    }
    if (recv && rsize) memset(gptr(recv, rsize), 0, rsize);
    return 0;
}

/* S-commands (rpc 0x80000593) still sent by the game's own libcdvd: recv[0] is the call's result.
 *   3 GetDiskType -> 0x14 (SCECdPS2DVD), 4 GetError -> 0 (SCECdErNO); any other -> 1 (done). Logged once each. */
static int cd_scmd_server(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize, uint32_t recv,
                          uint32_t rsize)
{
    static uint32_t seen[8];
    (void)c; (void)mode;
    uint32_t r = fno == 3 ? 0x14u : fno == 4 ? 0u : 1u;
    if (fno < 256 && !(seen[fno >> 5] & (1u << (fno & 31)))) {
        seen[fno >> 5] |= 1u << (fno & 31);
        LOG("CD_HLE: scmd fno %u send %u [%08x] recv %u -> %u\n", fno, ssize, ssize >= 4 ? gw(send) : 0, rsize, r);
    }
    if (recv && rsize) {
        memset(gptr(recv, rsize), 0, rsize);
        if (rsize >= 4) sw_(recv, r);
    }
    return 0;
}

/* libpc scePcStop at 0x26d448: mfps v1,0; clear CTE (bit 31); mtps v1,0 - the EE performance counters do not exist
 * here, and mfps/mtps are not translated (the function is a stub that stops the run). Nothing to do. */
HLE_SCE(scePcStop) { (void)c; }
/* libpc scePcStart(control, counter0, counter1) at 0x26d3e0: enters kernel mode (di / mtc0 sr / eret) to write
 * mtps/mtpc - performance counters, not translated and not needed. */
HLE_SCE(scePcStart) { (void)c; }

/* fileio directories: the core's sceDopen answers -2 (no such directory); the game's dread/dclose (fio 11 / 10)
 * must not reach its own fileio either, so they answer "no more entries" / done. */
HLE_SCE(sceDread) { LOG("FIO_HLE: sceDread(%d) -> 0\n", (int)ARG(0)); RET(0); }
HLE_SCE(sceDclose) { RET(0); }

/* The game probes the PS2 hard disk (hdd0:, pfs0:, hdd.irx) through fileio calls that wait on a semaphore the IOP's
 * end-of-RPC interrupt signals - there is no IOP, so the HLE answers them at the API: no HDD (-1), as on a console
 * without one (PCSX2: "dev9: unknown dev9 hardware", ATAD.IRX -200). */
HLE_SCE(sceDevctl) { LOG("FIO_HLE: sceDevctl(\"%s\", %x) -> -1 (no HDD)\n", gstr(ARG(0)), ARG(1)); RET(-1); }
HLE_SCE(fioCmd20) { LOG("FIO_HLE: fio 20 (\"%s\", \"%s\") -> -1 (no HDD)\n", gstr(ARG(0)), gstr(ARG(1))); RET(-1); }
HLE_SCE(fioCmd26) { LOG("FIO_HLE: fio 26 (%x, %x) -> -1\n", ARG(0), ARG(1)); RET(-1); }
HLE_SCE(fioPathCmd) { LOG("FIO_HLE: 002590f0(\"%s\", %u) -> -1 (no HDD)\n", gstr(ARG(0)), ARG(1)); RET(-1); }

/* SquareSounds sound driver (LIBSSL.IRX, rpc 0x11): the game sends 8 KB command buffers (send == recv, 0x62d980)
 * through fn_001ed888. Silent responder for now: commands accepted, buffer left as sent, each fno logged once. */
static uint32_t snd_calls, snd_cleared;
void snd_idle(void);
static int snd_server(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize, uint32_t recv,
                      uint32_t rsize)
{
    static uint32_t seen[8];
    (void)c; (void)mode;
    snd_calls++;
    if (fno < 256 && !(seen[fno >> 5] & (1u << (fno & 31)))) {
        seen[fno >> 5] |= 1u << (fno & 31);
        LOG("SND_HLE: fno %u send %08x/%u [%08x %08x %08x %08x] recv %08x/%u\n", fno, send, ssize,
            ssize >= 4 ? gw(send) : 0, ssize >= 8 ? gw(send + 4) : 0, ssize >= 12 ? gw(send + 8) : 0,
            ssize >= 16 ? gw(send + 12) : 0, recv, rsize);
    }
    return 0;
}

/* The game counts its pending sound requests in the word at 0x639880: fn_001ee2d8 & co. increment it when they
 * queue a 32-byte command (list at 0x62f980, sent with rpc 0x11 fno 30); no EE code decrements it - the IOP sound
 * driver clears it by DMA when it has worked through the requests. fn_001ee090 reads it ("sound busy"), and the
 * file loader (fn_001204c0 -> fn_00146b18) starts no load while it is not 0: with the silent driver the boot stopped
 * at "dktitle.x". EXPERIMENT (2026-11-26): clearing it also during the sound init (in the RPC) left the boot in state
 * 0 with the display off - a decision in state 0 depends on it. So it is cleared only at VBlank once the boot state
 * machine (word 0x2b8330) has reached state 1, the "wait for dktitle.x" state. */
#define SND_PENDING 0x639880u
#define SND_BUSY 0x639588u
#define BOOT_STATE 0x2B8330u
void snd_idle(void)
{
    if (gw(BOOT_STATE) >= 1 && gw(SND_PENDING)) {
        if (snd_cleared < 8) LOG("SND_HLE: pending-request counter %u cleared (boot state %u)\n", gw(SND_PENDING),
                                 gw(BOOT_STATE));
        snd_cleared++;
        sw_(SND_PENDING, 0);
    }
    /* 0x639588: the sound driver's busy word (only the IOP writes it; fn_1ee068 reads it). After 31 busy polls
       fn_11fd10 sets bit 1 of 0x2c1eb8 and the movie player (dkmovie.x loop at 0xf22680) waits forever. There is no
       sound driver: report it idle. */
    if (gw(SND_BUSY)) {
        static int logged;
        if (logged++ < 4) LOG("SND_HLE: busy word 0x639588 = %u cleared (boot state %u)\n", gw(SND_BUSY), gw(BOOT_STATE));
        sw_(SND_BUSY, 0);
    }
}

/* the IOP side of the pack, once a frame (called by the renderer's hle_pack_vblank) */
uint32_t pack_autopad_vbl(void) { return autopad_vbl; }

/* scripted tests: what the game's pad state (0x2c2020 + 112 * n: +4 held, +8 newly pressed) took from the record */
static void autopad_trace(void)
{
    static uint32_t last[2];
    static int n;
    if (autopad_n <= 0 || n >= 200) return;
    for (int k = 0; k < 2; k++) {
        uint32_t pr = gw(0x2c2028u + 112u * k), hd = gw(0x2c2024u + 112u * k);
        if (pr != last[k] && pr) { LOG("AUTOPAD: VBlank %u game pad %d pressed %08x held %08x\n", autopad_vbl, k, pr, hd); n++; }
        last[k] = pr;
    }
}

void kh_vtxlog(R5900Ctx *c)   /* DIAG: fn_1B59C0 vertex in (vf29 ints) and transformed vf31, one frame */
{
    static unsigned n, armed_vbl;
    if (autopad_vbl < 3300) return;
    if (!armed_vbl) armed_vbl = autopad_vbl;
    if (autopad_vbl != armed_vbl || n >= 400) return;
    n++;
    const int32_t *v = (const int32_t *)&c->vu0.vf[29];
    const float *o = (const float *)&c->vu0.vf[31];
    LOG("VTX: %u dst %08x src %08x in %d %d %d | out %g %g %g %g | mac %x\n", n, (uint32_t)c->r[7].d[0],
        (uint32_t)c->r[8].d[0], v[0], v[1], v[2], o[0], o[1], o[2], o[3], c->vu0.vi[17]);
}

void pack_iop_vblank(void)
{
    if (autopad_vbl % 300 == 0 && autopad_vbl >= 3000) {   /* DIAG: the floor renderer's matrix (fn_1B59C0 vf24-27) */
        uint32_t p = gw(0x320u);                       /* scratchpad 0x70000320 (aliased to guest 0x320) */
        const float *m = (const float *)gptr(p & 0x1FFFFF0u, 64);
        LOG("MAT: vbl %u ptr %08x | %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g\n", autopad_vbl, p,
            m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
    }
    autopad_vbl++;
    autopad_trace();
    gt_report();
    vu1_write_dumps();
    dbc_update();
    snd_idle();
}

/* fileio server (rpc 0x80000001) for the game's fileio functions that are not bound in hooks.def: 255 (init) is
 * answered ok; any other command is logged once (the function still to bind) and answered -1 (error). */
static int fio_server(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize, uint32_t recv,
                      uint32_t rsize)
{
    static uint32_t seen[8];
    (void)c; (void)mode;
    int32_t r = fno == 255 ? 0 : -1;
    if (fno < 256 && !(seen[fno >> 5] & (1u << (fno & 31)))) {
        seen[fno >> 5] |= 1u << (fno & 31);
        LOG("FIO_HLE: fno %u send %08x/%u [%s] recv %u -> %d\n", fno, send, ssize,
            ssize >= 4 && fno != 255 ? gstr(send) : "", rsize, (int)r);
    }
    if (recv && rsize) {
        memset(gptr(recv, rsize), 0, rsize);
        if (rsize >= 4) sw_(recv, (uint32_t)r);
    }
    return 0;
}

void hle_pack_boot_init(void)
{
    overlay_init();
}

void hle_gs_report(void);                      /* hle_gs.c */

void hle_pack_report(void)
{
    hle_gs_report();
}

void hle_pack_iop_init(void)
{
    hle_rpc_register(0x80000900u, dbc_server);
    hle_rpc_register(0x8000091bu, dbc_server);
    hle_rpc_register(0x80000595u, cd_ncmd_server);
    hle_rpc_register(0x80000593u, cd_scmd_server);
    hle_rpc_register(0x80000001u, fio_server);
    hle_rpc_register(0x00000011u, snd_server);
}

void hle_pack_iop_report(void)
{
    LOG("DBC_HLE: %u calls, %d distinct commands\n", dbc_calls, dbc_nseen);
    LOG("CD_HLE: %u sceCdRead calls, %u sectors, %u failed\n", cd_reads, cd_sectors, cd_fails);
    LOG("SND_HLE: %u calls, pending-request counter cleared %u times\n", snd_calls, snd_cleared);
}

/* ---- the game's cooperative task scheduler (main ELF, 0x247d88-0x24b080; used by the movie player dkmovie.x).
 * 0x24abe0 (run): saves the caller's registers in the scheduler [0x463d30], sorts the tasks of the array
 * [0x463d2c] ([0x463d38] tasks, 0x10320 bytes apart) into 16 priority queues (+32) and, for every task with an entry
 * (+176 != 0) whose wait count (+784) drops to 0, loads its registers and sp (+192) and jumps to it; 0x24ae78
 * (yield(frames)) saves the task's registers, sets +784 = frames, +768 = 0 and goes on with the next task; at the end
 * the caller's registers come back and v0 = the tasks visited (+752). The original switches stacks by loading sp:
 * in the translated C the host call stack does not follow, so 0x24abe0 "returned" to its caller with the task's
 * registers (dkmovie.x FATAL jalr). Here every task is a host coroutine (hle_plat_ctx_*, as the guest threads) with
 * its own host stack; the guest registers are saved / restored around each switch. */
#define MOVIE_SKIP 1                   /* 1: dkmovie.x movies end at once (no IPU HLE yet), see gt_report */
#define GT_MAX 32
#define GT_STACK (64u * 1024u)
typedef struct {
    uint32_t task;                     /* guest task struct */
    int started, ended;
    void *stack;
    hle_hostctx hc;
    R5900Ctx regs;                     /* the task's registers while it is suspended */
} GuestTask;
static GuestTask gtask[GT_MAX];
static int ngtask;
static uint32_t gt_runs_seen, gt_idle_vbl = 1000;
/* the movie player is active: the task scheduler (only the player uses it) ran in this or the last VBlank (a looser
   window let a new START pulse land in gameplay after the intro movie: the game paused).
   Called once per VBlank (dbc_update); tasks stay registered after a movie, so "started" alone is not enough. */
static int movie_task_running(void)
{
    extern uint32_t gt_runs_pub(void);
    uint32_t r = gt_runs_pub();
    if (r != gt_runs_seen) { gt_runs_seen = r; gt_idle_vbl = 0; }
    else if (gt_idle_vbl < 1000) gt_idle_vbl++;
    return ngtask && gt_idle_vbl <= 1;           /* ran this VBlank or the last: a START pulse never outlives the movie */
}
static GuestTask *gt_cur;
static R5900Ctx *gt_c;
static hle_hostctx *gt_sched_hc;
static uint32_t gt_resumes, gt_yields, gt_runs;
uint32_t gt_runs_pub(void) { return gt_runs; }
void gt_report(void);

static uint64_t gd(uint32_t a) { return (uint64_t)gw(a) | (uint64_t)gw(a + 4) << 32; }

static void gt_entry(void)
{
    GuestTask *t = gt_cur;
    R5900Ctx *c = gt_c;
    rc_dispatch(c, (uint32_t)c->r[31].d[0]);            /* the task's entry: tasks loop on yield, never return */
    LOG("TASK_HLE: task %08x returned from its entry (ended)\n", t->task);
    t->ended = 1;
    sw_(t->task + 176, 0);
    t->regs = *c;
    hle_plat_ctx_swap(&t->hc, gt_sched_hc);
    for (;;) hle_plat_ctx_swap(&t->hc, gt_sched_hc);    /* never resumed */
}

static GuestTask *gt_find(uint32_t task)
{
    for (int i = 0; i < ngtask; i++) if (gtask[i].task == task) return &gtask[i];
    if (ngtask == GT_MAX) { LOG("TASK_HLE: more than %d tasks\n", GT_MAX); return NULL; }
    GuestTask *t = &gtask[ngtask++];
    memset(t, 0, sizeof *t);
    t->task = task;
    t->stack = hle_plat_stack_alloc(GT_STACK);
    LOG("TASK_HLE: task %08x -> host coroutine %d (entry %08x, guest sp %08x, priority %u)\n", task, ngtask - 1,
        gw(task + 176), gw(task + 192), gw(task + 32));
    return t;
}

/* 0x185ac0 (a0, a1, a2): not translated by PS2RC (MMI pextlw / pextlh / psrlw / ppach / ppacb + VU0 macro vitof0 /
   vmul / vftoi0). A colour fade step: p = a0 + [[a2 + 12]] + 160 holds 4 u16 channels; when [0x61095c] == 0 and
   the object [0x6105a0] has none of the bits 0xFF0000FF00 of its doubleword +176: if [a1] == [a0 + 12] the 4 u16
   deltas at a1 + 4 are added to the channels; then RGBA bytes = ((int)(channel_i * scale_i)) >> 7 (scale = the 4
   floats at [0x6105a0] + 48, truncation as vftoi0, low byte as ppacb) -> the word at p + 8. */
static inline uint32_t gh16(uint32_t a) { return (uint32_t)gb(a) | (uint32_t)gb(a + 1) << 8; }
static inline void sh16(uint32_t a, uint32_t v) { sb_(a, (uint8_t)v); sb_(a + 1, (uint8_t)(v >> 8)); }
HLE_SCE(fn_185ac0)
{
    uint32_t a0 = (uint32_t)c->r[4].d[0], a1 = (uint32_t)c->r[5].d[0], a2 = (uint32_t)c->r[6].d[0];
    uint32_t p = a0 + gw(gw(a2 + 12)) + 160;
    if (gw(0x0061095Cu)) return;
    uint32_t obj = gw(0x006105A0u);
    uint64_t flags = (uint64_t)gw(obj + 176) | (uint64_t)gw(obj + 180) << 32;
    if (flags & 0x000000FF0000FF00ull) return;
    if (gw(a1) == gw(a0 + 12))
        for (int i = 0; i < 4; i++) sh16(p + 2u * i, (gh16(p + 2u * i) + gh16(a1 + 4u + 2u * i)) & 0xFFFFu);
    uint32_t sc = obj + 48, out = 0;
    for (int i = 0; i < 4; i++) {
        union { uint32_t u; float f; } s = {gw(sc + 4u * i)};
        float r = (float)gh16(p + 2u * i) * s.f;
        int32_t v = r >= 2147483520.0f ? 0x7FFFFFFF : r <= -2147483648.0f ? (int32_t)0x80000000 : (int32_t)r;
        out |= (((uint32_t)v >> 7) & 0xFFu) << (8 * i);
    }
    sw_(p + 8, out);
    c->r[2].d[0] = out;
}

/* The game's movie API (main ELF), hooked to know the movie's phase (gt_report emulates the player's status):
   0x110e38 load(id): [0x4d2994] = id, [0x2b9030] = 0 ("loaded" flag, set by the callback 0x110de0), then
            file_load_request(0x486c60, 0xf20000, 0x110de0, 0) loads dkmovie.x into the overlay window;
   0x110e78 play(): fn_113a40(2); fn_1eec00(123); dkmovie.x entry 0xf20000(1, 0). */
static int movie_phase;                 /* 0 none, 1 loaded (status 2 wanted), 2 played (status 4 wanted) */
HLE_SCE(movie_load)
{
    static int logged;
    if (logged++ < 8) LOG("MOVIE_HLE: load movie %u (vtime %.3f)\n", (uint32_t)c->r[4].d[0], (double)hle_vtime / EE_HZ);
    movie_phase = 1;
    sw_(0x4D2994u, (uint32_t)c->r[4].d[0]);
    sw_(0x2B9030u, 0);
    c->r[4].d[0] = 0x00486C60u;
    c->r[5].d[0] = 0x00F20000u;
    c->r[6].d[0] = 0x00110DE0u;
    c->r[7].d[0] = 0;
    rc_dispatch(c, 0x00120590u);        /* tail call: returns to our caller */
}

HLE_SCE(movie_play)
{
    static int logged;
    if (logged++ < 8) LOG("MOVIE_HLE: play (vtime %.3f)\n", (double)hle_vtime / EE_HZ);
    uint64_t ra = c->r[31].d[0];
    c->r[4].d[0] = 2;
    c->r[31].d[0] = 0x00110E88u;
    rc_dispatch(c, 0x00113A40u);
    c->r[4].d[0] = 123;
    c->r[31].d[0] = 0x00110E90u;
    rc_dispatch(c, 0x001EEC00u);
    c->r[4].d[0] = 1;
    c->r[5].d[0] = 0;
    c->r[31].d[0] = ra;
    rc_dispatch(c, 0x00F20000u);        /* tail call into dkmovie.x */
    movie_phase = 2;
}

/* DIAG: the event script interpreter's command dispatch 0x1ddcb8 (a0 = script context, a1 = command): calls the
   handler of the table 0x3d4a20 as the original does, and logs the commands (first use of each in order; every
   ~300 VBlanks the most frequent ones and their return values) - where a script waits */
static uint32_t evt_cnt[750], evt_ret[750], evt_seen[750 / 32 + 1], evt_win_vb;
HLE_SCE(evt_dispatch)
{
    uint32_t op = (uint32_t)c->r[5].d[0], ctx = (uint32_t)c->r[4].d[0];
    if (op >= 750) { LOG("EVTDIAG: command %u out of the table (context %08x)\n", op, ctx); c->r[2].d[0] = 0; return; }
    uint32_t h = gw(0x3D4A20u + 4u * op);
    uint64_t ra = c->r[31].d[0];
    c->r[31].d[0] = 0x001DDCD8u;
    rc_dispatch(c, h);
    c->r[31].d[0] = ra;
    uint32_t v = (uint32_t)c->r[2].d[0];
    if (!(evt_seen[op >> 5] & (1u << (op & 31)))) {
        evt_seen[op >> 5] |= 1u << (op & 31);
        static int first;
        if (first++ < 300) LOG("EVTDIAG: first command %u (handler %08x, context %08x) -> %u, vtime %.3f\n", op, h, ctx, v,
                               (double)hle_vtime / EE_HZ);
    }
    evt_cnt[op]++;
    evt_ret[op] = v;
}

static void evt_report(uint32_t vb)
{
    if (vb - evt_win_vb < 300) return;
    evt_win_vb = vb;
    uint32_t best[6] = {0}, bn = 0;
    for (int k = 0; k < 6; k++) {
        uint32_t m = 0, mi = 0;
        for (uint32_t i = 0; i < 750; i++)
            if (evt_cnt[i] > m) { int dup = 0; for (uint32_t j = 0; j < bn; j++) dup |= best[j] == i; if (!dup) { m = evt_cnt[i]; mi = i; } }
        if (!m) break;
        best[bn++] = mi;
    }
    if (!bn) return;
    LOG("EVTDIAG: VBlank %u, commands in the last window:", vb);
    for (uint32_t j = 0; j < bn; j++) LOG(" %u x%u (-> %u)", best[j], evt_cnt[best[j]], evt_ret[best[j]]);
    LOG("\n");
    memset(evt_cnt, 0, sizeof evt_cnt);
}

HLE_SCE(task_sched_run)
{
    R5900Ctx caller = *c;
    gt_runs++;
    hle_hostctx here;
    hle_hostctx *outer_hc = gt_sched_hc;
    GuestTask *outer_cur = gt_cur;
    gt_sched_hc = &here;
    uint32_t sched = gw(0x463d30), arr = gw(0x463d2c), n = gw(0x463d38), count = 0;
    for (uint32_t p = 0; p < 16; p++)
        for (uint32_t i = 0; i < n; i++) {
            uint32_t task = arr + i * 0x10320u;
            if (!gw(task + 176) || (gw(task + 32) & 15) != p) continue;
            count++;
            uint32_t w = gw(task + 784) - 1;
            sw_(task + 784, w);
            if (w) continue;
            GuestTask *t = gt_find(task);
            if (!t || t->ended) continue;
            sw_(sched + 720, task);
            if (!t->started) {                          /* first run: the caller's registers + the task's own */
                t->regs = caller;
                for (int k = 0; k < 8; k++) t->regs.r[16 + k].d[0] = gd(task + 48 + 16u * k);
                t->regs.r[31].d[0] = (uint64_t)(int64_t)(int32_t)gw(task + 176);
                t->regs.r[29].d[0] = (uint64_t)(int64_t)(int32_t)gw(task + 192);
                t->regs.r[4].d[0] = task;
                t->regs.r[9].d[0] = task;              /* t1: the entry trampoline 0x24ab9c reads a0-a3 from 0(t1) */
                if (!gw(task + 768)) {
                    t->regs.r[30].d[0] = gd(task + 208);
                    t->regs.r[28].d[0] = gd(task + 224);
                    t->regs.r[27].d[0] = gd(task + 240);
                }
                hle_plat_ctx_make(&t->hc, t->stack, GT_STACK, gt_entry);
                t->started = 1;
            }
            *c = t->regs;
            gt_cur = t;
            gt_c = c;
            gt_resumes++;
            hle_plat_ctx_swap(&here, &t->hc);           /* runs until the task yields */
        }
    sw_(sched + 752, count);
    gt_sched_hc = outer_hc;
    gt_cur = outer_cur;
    *c = caller;
    RET(count);
}

HLE_SCE(task_yield)
{
    GuestTask *t = gt_cur;
    if (!t || !gt_sched_hc) { LOG("TASK_HLE: yield outside a task (ra %08x)\n", (uint32_t)c->r[31].d[0]); return; }
    if (c != gt_c) LOG("TASK_HLE: WARNING task %08x yields on another register context\n", t->task);
    sw_(t->task + 784, (uint32_t)c->r[4].d[0]);
    sw_(t->task + 768, 0);
    t->regs = *c;
    gt_yields++;
    hle_plat_ctx_swap(&t->hc, gt_sched_hc);             /* back to task_sched_run; resumed with *c = t->regs */
}

/* call targets with no translated function (core hle_main.c rt_fatal "dispatch", 2_ps2rc_cambios patch 7):
   0x24ae78 = the scheduler's yield, reached only from the overlays (dktitle.x / dkmovie.x jal 0x24ae78) */
/* 0x1000c8: a small function right after crt0 (sp -= 16; jal 0x106a40 = set up two buffers; v0 = 0). Function
   discovery missed it, and the core's nop alias then entered fn_00100000 = crt0 itself: confirming NEW GAME
   restarted the whole program (SetupThread, IOP reboot, boot state 0 = title). Its real body: */
static void ctor_1000c8(R5900Ctx *c)
{
    uint64_t ra = c->r[31].d[0];
    c->r[31].d[0] = 0x001000d8u;
    rc_dispatch(c, 0x00106a40u);
    c->r[31].d[0] = ra;
    c->r[2].d[0] = 0;
}

rc_fn hle_pack_dispatch_miss(int ov, uint32_t a)
{
    static int logged, logged2;
    if (ov == 0 && a == 0x001000c8u) {
        if (!logged2++) LOG("PACK: 0x1000c8 (buffer set-up after crt0) served by the pack, not the crt0 nop alias\n");
        return ctor_1000c8;
    }
    if (ov == 0 && a == 0x0024ae78u) {
        if (!logged++) LOG("TASK_HLE: yield (0x24ae78) served by the pack\n");
        return hle_fn_task_yield;
    }
    return NULL;
}

/* every VBlank: the movie skip (dkmovie.x) */
void gt_report(void)
{
    {                                   /* DIAG: the system status word 0x375bc0 (bit 0 = screen blacked out, 0x100328) */
        static uint32_t last = 0xFFFFFFFFu, n;
        uint32_t v = gw(0x375BC0u);
        if (v != last && n < 40) {
            n++;
            LOG("SYSDIAG: [0x375bc0] %08x -> %08x (vtime %.3f, overlay %d, boot state %d, task %d run %d, movie ctx %08x)\n",
                last, v, (double)hle_vtime / EE_HZ, rc_overlay_current, (int)gw(0x2B8330u), ngtask,
                ngtask ? gtask[0].started : -1, rc_overlay_current == 2 ? gw(0xF281F0u) : 0);
            last = v;
        }
        static uint32_t vb;                 /* DIAG: the frame time step (0x1102c0) and the screen brightness (fades) */
        evt_report(vb + 1);
        if (++vb % 300 == 0 && vb >= 1500 && vb <= 9000) {
            union { uint32_t u; float f; } st = {gw(0x2B8344u)}, base = {gw(0x2B8334u)}, sc = {gw(0x2B8348u)};
            LOG("SYSDIAG: VBlank %u: step %.3f = vblanks %u x base %.4f x scale %.3f (min %u, x2 %u); brightness "
                "%u %u %u %u\n", vb, st.f, gw(0x4D2844u), base.f, sc.f, gw(0x2B8354u), gw(0x2B8358u), gw(0x2B85C0u),
                gw(0x2B85C4u), gw(0x2B85C8u), gw(0x2B85CCu));
            uint32_t mctx = rc_overlay_current == 2 ? gw(0xF281F0u) : 0;
            LOG("SYSDIAG: movie: overlay %d, loaded %u, skip %u, ctx %08x flags %08x, status fn %08x, mode %u %u, "
                "phase %d, boot state %d, [2c1ea8] %08x [358be0] %u\n", rc_overlay_current, gw(0x2B9030u),
                gw(0x2B9084u), mctx, mctx ? gw(mctx + 0x3DDD0u) : 0, gw(0xF28204u), gw(0x2B834Cu), gw(0x2B8360u),
                movie_phase, (int)gw(0x2B8330u), gw(0x2C1EA8u), gw(0x358BE0u));
            /* DIAG: the 4 actor slots event command 33 waits on (0x1cdfc8): present byte 0x3854e0 + i, state byte
               0x386510 + i (33 goes on when every present slot is in state 7) */
            LOG("SYSDIAG: actors: present %02x %02x %02x %02x, state %d %d %d %d, [375bc0] %08x\n", gb(0x3854E0u),
                gb(0x3854E1u), gb(0x3854E2u), gb(0x3854E3u), (int8_t)gb(0x386510u), (int8_t)gb(0x386511u),
                (int8_t)gb(0x386512u), (int8_t)gb(0x386513u), gw(0x375BC0u));
            extern uint32_t gs_finishes, hle_gs_csr;
            LOG("SYSDIAG: GS FINISH writes %u, CSR %08x\n", gs_finishes, hle_gs_csr);
        }
    }
    /* The game's own movies (after NEW GAME; the boot state machine stays below 11): without an IPU their stream is
       never decoded, so the player never gets ready nor ends. The game drives a movie as load (0x110e38) -> wait for
       status 2 -> play (0x110e78) -> wait for status 4 (main flow 0x1096f8..0x1097e4; event script commands 584 /
       585 / 489 / 490). dkmovie.x's status function 0xf278d0 reads the player context [0xf281f0], flags word at
       +0x3DDD0: 0x40000 -> 5, 0x8000 -> 4, 0x4 -> 3 (playing), 0x200 -> 2 (ready), 0x40 -> 3, else 0. While a
       movie plays the game runs the player's update 0xf20140: status 5 = abort (fn_110fc8: after NEW GAME it goes
       back to the title), status 4 = the natural end (0xf200f8: [0x358be0] = 1, bit 0x40 of [0x2c1ea8] off).
       Emulated by phase (movie_phase, set by the load / play hooks): loaded -> 0x200 (ready), played -> 0x8000
       (finished). */
    {
        static int logged;
        uint32_t ctx = rc_overlay_current == 2 ? gw(0xF281F0u) : 0;
        if (MOVIE_SKIP && ctx && (int32_t)gw(0x2B8330u) < 11 && movie_phase) {
            /* the movie's width (halfword 0xf28210, overlay command 3 = fn_110ee8) comes from the MPEG sequence header,
               never decoded here: the screen-mode switch 0x106088 sets the display to (width, 448) and divides by it
               (fn_261ca0: MAGH = (2560 + w - 1) / w -> BREAK 7 at 0x261d78, then the game restarted to the title) */
            uint32_t mw = gw(0xF28210u);
            if (!(mw & 0xFFFFu)) sw_(0xF28210u, (mw & 0xFFFF0000u) | 512u);
            /* played: first "finished" (0x8000, status 4: the event script's command 490 / the main flow go on, the
               update 0xf20140 runs 0xf200f8), ~20 VBlanks later "closed" (0x40000, status 5: the update runs
               fn_110fc8 - [0x2b9084] = 1, [0x2b9030] = 0, the screen leaves the movie mode - and drops itself) */
            static uint32_t played_vbl;
            if (movie_phase == 2 && !played_vbl) played_vbl = 1;
            else if (movie_phase == 2 && played_vbl < 1000) played_vbl++;
            if (movie_phase != 2) played_vbl = 0;
            uint32_t add = movie_phase == 1 ? 0x200u : played_vbl > 20 ? 0x40000u | 0x8000u : 0x8000u;
            uint32_t fl = gw(ctx + 0x3DDD0u), want = fl | add;
            if (want != fl) {
                if (logged++ < 16)
                    LOG("MOVIE_HLE: game movie (context %08x, flags %08x): %s (vtime %.3f)\n", ctx, fl,
                        movie_phase == 1 ? "ready (flag 0x200, status 2)" : (add & 0x40000u) ?
                        "closed (flag 0x40000, status 5)" : "finished (flag 0x8000, status 4)",
                        (double)hle_vtime / EE_HZ);
                sw_(ctx + 0x3DDD0u, want);
            }
        }
    }
    /* ACTOR_UNSTICK (reversible shortcut, 2026-11-28): event command 33 (0x1cdfc8) waits until every present actor
       slot (byte 0x3854e0 + i) has state 7 (byte 0x386510 + i). In the opening scene slot 0 goes 0 -> 2 -> 4 and stays
       in 4 (root cause not found yet: the per-state functions of the actor task 0x1cd620). A present slot whose state
       did not change for 120 VBlanks and is not 7 is set to 7 (logged); 0 disables it. */
#ifndef ACTOR_UNSTICK
#define ACTOR_UNSTICK 0          /* off: in a long enough run slot 0 leaves state 4 by itself (log BF) */
#endif
    if (ACTOR_UNSTICK && (int32_t)gw(0x2B8330u) < 11) {
        static uint8_t last[4];
        static uint32_t same[4], logged;
        for (int i = 0; i < 4; i++) {
            uint8_t present = gb(0x3854E0u + i), st = gb(0x386510u + i);
            if (!present || st == 7 || st != last[i]) { last[i] = st; same[i] = 0; continue; }
            if (++same[i] >= 120) {
                if (logged++ < 16)
                    LOG("ACTOR_HLE: slot %d stuck in state %u for 120 VBlanks -> 7 (event command 33 goes on), vtime %.3f\n",
                        i, st, (double)hle_vtime / EE_HZ);
                sb_(0x386510u + i, 7);
                last[i] = 7;
                same[i] = 0;
            }
        }
    }
    /* Movies are skipped: there is no IPU (MPEG decoder) HLE. dkmovie.x's player loop (0xf22680, via fn_f220a8)
       ends when 0x663a4c == 0 and 0x663a48 == 1 (fn_248580 / fn_248590 set them; the player puts -1 / -1 while it
       waits for decoded data). While dkmovie.x is loaded and its task runs, report "movie finished" - on the title
       only (boot state >= 11): the game's own movies go through the ready / finished phases above. */
    if (MOVIE_SKIP && rc_overlay_current == 2 && ngtask && gtask[0].started && (int32_t)gw(0x2B8330u) >= 11 &&
        (gw(0x663a4c) != 0 || gw(0x663a48) != 1)) {
        static int logged;
        if (logged++ < 4) LOG("MOVIE_HLE: movie skipped (flags 663a48 %08x 663a4c %08x -> 1 / 0, vtime %.3f)\n",
                              gw(0x663a48), gw(0x663a4c), (double)hle_vtime / EE_HZ);
        sw_(0x663a48, 1);
        sw_(0x663a4c, 0);
    }
}

/* ---- VU1 micro programs (MSCAL / MSCNT from VIF1; core hle_mmio.c, parche 9). The microcode is translated to C on
 * the user's PC by ps2rc.vu.micro_gen in VU1 mode (3_scripts/vu1/gen_vu1.ps1 -> src/gen_kh_vu1_*.c + the table
 * src/gen_kh_vu1_table.c in the build copy of the pack, never in the repository). An image no program matches is
 * dumped once as vu1_<fnv32>.bin next to the EBOOT (input of gen_vu1.ps1). The VU1 register file is a private
 * R5900Ctx (its vu0 field: the generated code addresses c->vu0); MSCNT continues at the TPC the last program left. */
typedef struct {
    int (*run)(R5900Ctx *c, uint32_t addr);
    int (*is_code)(const void *code, uint32_t nbytes);
    const uint32_t *nbytes;
} KhVu1Prog;
extern const KhVu1Prog kh_vu1_progs[] __attribute__((weak));
extern const int kh_vu1_nprogs __attribute__((weak));
void hle_gs_gif_feed(const void *data, uint32_t bytes);
int hle_pack_write_file(const char *base, const void *data, uint32_t len);
uint32_t rt_vu1_top, rt_vu1_itop;                  /* XTOP / XITOP of the running batch (generated code) */
static R5900Ctx vu1c;
static uint32_t vu1_tpc, vu1_runs, vu1_missing, vu1_badentry, vu1_kicks;
static const KhVu1Prog *vu1_cur;
static uint32_t vu1_cur_len;
static uint8_t vu1_cur_tail[64];
static uint32_t vu1_dumped[64];
static int vu1_ndumped;
#define VU1_PEND 4
static struct { uint8_t img[16384]; uint32_t len, h, addr; } vu1_pend[VU1_PEND];
static int vu1_npend;

/* the queued microcode images, written outside the interrupt context (pack_iop_vblank) */
void vu1_write_dumps(void);
void vu1_write_dumps(void)
{
    int hle_pack_write_file(const char *base, const void *data, uint32_t len);
    for (int i = 0; i < vu1_npend; i++) {
        char name[48];
        snprintf(name, sizeof name, "vu1_%08x.bin", vu1_pend[i].h);
        int r = hle_pack_write_file(name, vu1_pend[i].img, vu1_pend[i].len);
        LOG("VU1_HLE: no translated program for the loaded microcode (%u bytes, fnv %08x, MSCAL %04x): %s %s\n",
            vu1_pend[i].len, vu1_pend[i].h, vu1_pend[i].addr, r ? "could not write" : "dumped as", name);
    }
    vu1_npend = 0;
}

static uint32_t fnv32(const uint8_t *p, uint32_t n)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

/* the program for the loaded microcode; *fresh = 1 when the image changed since the last look (the result, found or
   not, is cached by length + last 64 bytes: hashing up to 16 KB at each of the ~1,500 MSCAL / MSCNT per second
   stalled the game) */
static int vu1_cache_ok;
static const KhVu1Prog *vu1_find(int *fresh)
{
    uint32_t len = rt_vu1_micro_len;
    *fresh = 0;
    if (vu1_cache_ok && len == vu1_cur_len && len >= 64 && !memcmp(rt_vu1_micro + len - 64, vu1_cur_tail, 64))
        return vu1_cur;
    *fresh = 1;
    vu1_cache_ok = 1;
    vu1_cur = NULL;
    if (&kh_vu1_nprogs && kh_vu1_progs)
        for (int i = 0; i < kh_vu1_nprogs; i++)
            if (*kh_vu1_progs[i].nbytes == len && kh_vu1_progs[i].is_code(rt_vu1_micro, len)) {
                vu1_cur = &kh_vu1_progs[i];
                break;
            }
    vu1_cur_len = len;
    if (len >= 64) memcpy(vu1_cur_tail, rt_vu1_micro + len - 64, 64);
    return vu1_cur;
}

static uint32_t vu1_cur_nbytes, vu1_cur_entry;      /* DIAG: the program of the last MSCAL */
void hle_pack_vu1_mscal(uint32_t addr, uint32_t top, uint32_t itop)
{
    rt_vu1_top = top;
    rt_vu1_itop = itop;
    if (addr == 0xFFFFFFFFu) addr = vu1_tpc;                                   /* MSCNT */
    int fresh;
    const KhVu1Prog *p = vu1_find(&fresh);
    if (!p) {
        vu1_missing++;
        if (!fresh) return;                         /* the same untranslated image as before: already handled */
        uint32_t len = rt_vu1_micro_len, h = fnv32(rt_vu1_micro, len);
        int seen = 0;
        for (int i = 0; i < vu1_ndumped; i++) seen |= vu1_dumped[i] == h;
        if (!seen && vu1_ndumped < 64 && vu1_npend < VU1_PEND) {
            /* queued: MSCAL comes from a DMA kick, often inside the game's interrupt handler, where file I/O hangs the
               PSP (PPSSPP froze at frame 2014); written at the next VBlank (vu1_write_dumps) */
            vu1_dumped[vu1_ndumped++] = h;
            memcpy(vu1_pend[vu1_npend].img, rt_vu1_micro, len);
            vu1_pend[vu1_npend].len = len;
            vu1_pend[vu1_npend].h = h;
            vu1_pend[vu1_npend].addr = addr;
            vu1_npend++;
        }
        return;
    }
    vu1_runs++;
    vu1_cur_nbytes = *p->nbytes; vu1_cur_entry = addr;
    if (p->run(&vu1c, addr)) {
        if (vu1_badentry++ < 8) LOG("VU1_HLE: entry %04x is not translated (program of %u bytes)\n", addr, *p->nbytes);
        return;
    }
    if (vu1c.vu0.vi[26] & 0x10000u) {                 /* the loop guard of the generated code (MG_GUARD_MAX) */
        static uint32_t stops;
        if (stops++ < 8) {
            LOG("VU1_HLE: program of %u bytes, entry %04x: the loop closed at %03x did not end - stopped (top %u, "
                "itop %u; vi01-vi15:", *p->nbytes, addr, vu1c.vu0.vi[26] & 0xFFFFu, top, itop);
            for (int i = 1; i < 16; i++) LOG(" %x", vu1c.vu0.vi[i]);
            LOG(")\n");
        }
        vu1_tpc = 0;
        return;
    }
    vu1_tpc = vu1c.vu0.vi[26] * 8u;
    if (vu1_runs == 1 || (vu1_runs & 0xFFFF) == 0 || (vu1_runs < 65536 && !(vu1_runs & (vu1_runs - 1))))
        LOG("VU1_HLE: %u runs, %u XGKICK, %u without a program, next TPC %04x\n", vu1_runs, vu1_kicks, vu1_missing,
            vu1_tpc);
}

/* XGKICK: the GIF packet at VU1 data memory quadword qa (to its EOP tag) to the pack's GS back-end (PATH1) */
void rt_vu1_xgkick(uint32_t qa);
void rt_vu1_xgkick(uint32_t qa)
{
    static uint64_t buf[2 * 1024];
    uint32_t q = qa & 0x3FF, n = 0;
    vu1_kicks++;
    for (int guard = 0; guard < 1024 && n < 1024; guard++) {
        uint64_t t[2];
        memcpy(t, rt_vu1_mem + (q << 4), 16);
        memcpy(buf + 2 * n, t, 16);
        n++;
        q = (q + 1) & 0x3FF;
        uint32_t nloop = (uint32_t)(t[0] & 0x7FFF), eop = (uint32_t)(t[0] >> 15) & 1;
        uint32_t flg = (uint32_t)(t[0] >> 58) & 3, nreg = (uint32_t)(t[0] >> 60) & 15;
        if (!nreg) nreg = 16;
        uint32_t qw = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
        for (uint32_t i = 0; i < qw && n < 1024; i++) {
            memcpy(buf + 2 * n, rt_vu1_mem + (q << 4), 16);
            n++;
            q = (q + 1) & 0x3FF;
        }
        if (eop) break;
    }
    {                                                  /* DIAG: a kick whose first GIFtag is all zero */
        uint64_t t0[2];
        static uint32_t zlog;
        memcpy(t0, rt_vu1_mem + ((qa & 0x3FF) << 4), 16);
        if (!t0[0] && !t0[1] && zlog < 12) {
            zlog++;
            LOG("VU1ZERO: XGKICK #%u at qw %u: program %u bytes entry %04x top %u itop %u, %u qwords; vi01-vi15:",
                vu1_kicks, qa & 0x3FF, vu1_cur_nbytes, vu1_cur_entry, rt_vu1_top, rt_vu1_itop, n);
            for (int i = 1; i < 16; i++) LOG(" %x", vu1c.vu0.vi[i]);
            LOG("; qw around:");
            for (int d = -3; d <= 3; d++) {
                uint32_t w[4];
                memcpy(w, rt_vu1_mem + (((qa + (uint32_t)d) & 0x3FF) << 4), 16);
                LOG(" %+d[%08x %08x %08x %08x]", d, w[3], w[2], w[1], w[0]);
            }
            LOG("\n");
        }
    }
    if (vu1_kicks >= 20000 && vu1_kicks < 20004) {     /* DIAG: a sample of the packets the VU1 sends */
        LOG("VU1DIAG: XGKICK #%u at qw %u, %u qwords:", vu1_kicks, qa & 0x3FF, n);
        for (uint32_t i = 0; i < n && i < 10; i++)
            LOG(" [%08x %08x %08x %08x]", (uint32_t)(buf[2 * i + 1] >> 32), (uint32_t)buf[2 * i + 1],
                (uint32_t)(buf[2 * i] >> 32), (uint32_t)buf[2 * i]);
        LOG("\n");
    }
    { extern uint32_t gs_feed_origin; gs_feed_origin = 1; hle_gs_gif_feed(buf, n * 16); gs_feed_origin = 0; }
}
