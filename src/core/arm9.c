/* ARM9 side of the machine: memory map, IO registers, CP15, BIOS SWIs, game card, Thumb stub. GPL-3.0-or-later. */
#include "machine.h"
#include "blocks.h"
#include "snapshot.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

CpuCtx arm9_ctx;
static uint8_t itcm[0x8000], dtcm[0x4000], pal[0x800], vram[0xA4000], vview[0x800000], vdummy[16], oam[0x800], io9[0x1100];
static uint32_t dtcm_base = 0x027C0000, dtcm_size = 0x4000;
static uint32_t cp15_ctrl, cp15_dtcm_reg, cp15_itcm_reg;
static int log_budget = 40;
uint32_t watch_lo, watch_hi;
uint32_t vw_lo, vw_hi; int vw_n = 1000;                      /* DBZ_VW=lo,hi (hex bus addresses): print who writes there (debug aid for the HD text work) */
static void vw_hit(uint32_t a, uint32_t v, int sz) {
    if ((v == 0 && getenv("DBZ_VWZERO") == NULL) || vw_n++ > 60) return; CpuCtx *c = &arm9_ctx; fprintf(stderr, "[vw] wr%d %08X <= %X  r0-3 %08X %08X %08X %08X blocks:", sz * 8, a, v, c->cpu.r[0], c->cpu.r[1], c->cpu.r[2], c->cpu.r[3]);
    { static int depth = -1; if (depth < 0) { depth = getenv("DBZ_VWDEPTH") ? atoi(getenv("DBZ_VWDEPTH")) : 6; if (depth < 1 || depth > 1000) depth = 6; } for (int i = 1; i <= depth; i++) fprintf(stderr, " %08X", c->trace[(c->trace_i - i) & 1023]); } { uint32_t d[12]; memcpy(d, io9 + 0xB0, 48); fprintf(stderr, " | dma0-3 sad/dad/cnt %08X %08X %08X, %08X %08X %08X", d[0], d[1], d[2], d[3], d[4], d[5]); }
    fprintf(stderr, "\n");
}
static void watch_hit(uint32_t a) { fprintf(stderr, "[watch] read of %08X\n", a); cpu_fatal(&arm9_ctx, arm9_ctx.pc, "watchpoint"); }
uint8_t *rt_ram(void) { return ram; }

static void unmapped(const char *what, uint32_t a, uint32_t v) {
    if (log_budget-- > 0) fprintf(stderr, "[arm9 bus] unmapped %s %08X (%08X)\n", what, a, v);
}

/* ---- VRAM banks A-I (storage in LCDC layout) mapped into the engines' BG/OBJ regions according to VRAMCNT ---- */
static const struct { uint16_t cnt; uint32_t flat, size; } vbank[9] = {
    { 0x240, 0x00000, 0x20000 }, { 0x241, 0x20000, 0x20000 }, { 0x242, 0x40000, 0x20000 }, { 0x243, 0x60000, 0x20000 }, { 0x244, 0x80000, 0x10000 },
    { 0x245, 0x90000, 0x4000 }, { 0x246, 0x94000, 0x4000 }, { 0x248, 0x98000, 0x8000 }, { 0x249, 0xA0000, 0x4000 } };
/* region 0 = engine A BG, 1 = engine B BG, 2 = engine A OBJ, 3 = engine B OBJ; returns the bank's offset inside the region or -1 */
static int64_t vbank_base(int b, int region) {
    uint8_t c = io9[vbank[b].cnt]; if (!(c & 0x80)) return -1;
    int mst = c & 7, ofs = (c >> 3) & 3; int64_t fg = (ofs & 1) * 0x4000 + (ofs & 2) * 0x8000;
    switch (region) {
    case 0: if (b < 4) return mst == 1 ? ofs * 0x20000 : -1; if (b == 4) return mst == 1 ? 0 : -1; if (b < 7) return mst == 1 ? fg : -1; return -1;
    case 1: if (b == 2) return mst == 4 ? 0 : -1; if (b == 7) return mst == 1 ? 0 : -1; if (b == 8) return mst == 1 ? 0x8000 : -1; return -1;
    case 2: if (b < 2) return mst == 2 ? (ofs & 1) * 0x20000 : -1; if (b == 4) return mst == 2 ? 0 : -1; if (b == 5 || b == 6) return mst == 2 ? fg : -1; return -1;
    default: if (b == 3) return mst == 4 ? 0 : -1; if (b == 8) return mst == 2 ? 0 : -1; return -1;
    }
}
/* which bank lies at every 16 KB of a region (the smallest bank): worked out again only when the game changes VRAMCNT */
static uint8_t *vpage[4][128]; static int vpage_ok;
static void build_vpage(void) {
    memset(vpage, 0, sizeof vpage); vpage_ok = 1;
    for (int r = 0; r < 4; r++) for (int b = 8; b >= 0; b--) {                 /* where banks lie over each other the first one is seen */
        int64_t base = vbank_base(b, r); if (base < 0) continue;
        for (uint32_t o = 0; o < vbank[b].size; o += 0x4000) vpage[r][(base + o) >> 14] = vram + vbank[b].flat + o;
    }
}
static uint8_t *vram_ptr(uint32_t a) {
    int region = (a >> 21) & 7; uint32_t off = a & 0x1FFFFF;
    if (region == 4) return off < sizeof vram ? vram + off : vdummy;
    if (region < 4) { if (!vpage_ok) build_vpage(); uint8_t *p = vpage[region][off >> 14]; if (p) return p + (off & 0x3FFF); }
    return vdummy;                                               /* unmapped VRAM reads garbage/zero, writes vanish */
}
const uint8_t *rt_vram_banks(void) { return vram; }
static void build_vview(void) {
    static int64_t was[4][9]; static int first = 1; int64_t now[4][9]; if (first) { memset(was, 0xFF, sizeof was); first = 0; }
    for (int r = 0; r < 4; r++) for (int b = 0; b < 9; b++) now[r][b] = vbank_base(b, r);
    if (memcmp(was, now, sizeof now)) {                          /* what lay there before is gone (nothing else is ever written into vview) */
        for (int r = 0; r < 4; r++) for (int b = 0; b < 9; b++) if (was[r][b] >= 0) memset(vview + r * 0x200000 + was[r][b], 0, vbank[b].size);
        memcpy(was, now, sizeof was);
    }
    for (int r = 0; r < 4; r++) for (int b = 0; b < 9; b++) { int64_t base = now[r][b]; if (base >= 0) memcpy(vview + r * 0x200000 + base, vram + vbank[b].flat, vbank[b].size); }
}

#define HOT static inline __attribute__((always_inline))          /* (this file is compiled with -O1, which inlines nothing by itself) */
static uint8_t *mem_other(uint32_t a);
HOT uint8_t *mem_ptr(uint32_t a) {
    if (a - dtcm_base < dtcm_size) return dtcm + (a - dtcm_base);
    if ((a >> 24) == 2) return ram + (a & 0x3FFFFF);
    return mem_other(a);
}
static uint8_t *mem_other(uint32_t a) {
    switch (a >> 24) {
    case 0x00: case 0x01: return itcm + (a & 0x7FFF);
    case 0x03:
        switch (wramcnt & 3) {                                   /* shared WRAM allocation */
        case 0: return swram + (a & 0x7FFF);
        case 1: return swram + 0x4000 + (a & 0x3FFF);
        case 2: return swram + (a & 0x3FFF);
        default: return NULL;
        }
    case 0x05: return pal + (a & 0x7FF);
    case 0x06: return vram_ptr(a);
    case 0x07: return oam + (a & 0x7FF);
    }
    return NULL;
}

uint32_t rt_peek9(uint32_t a) { uint8_t *p = mem_ptr(a); uint32_t v = 0; if (p) memcpy(&v, p, 4); return v; }

/* ---- hardware divider (0x280) and square-root unit (0x2B0): results are computed when read ---- */
static void math_update(void) {
    uint32_t cnt; memcpy(&cnt, io9 + 0x280, 4); int mode = cnt & 3;
    int64_t num, den, q, r; memcpy(&num, io9 + 0x290, 8); memcpy(&den, io9 + 0x298, 8);
    if (mode == 0) { num = (int32_t)num; den = (int32_t)den; } else if (mode == 1) den = (int32_t)den;
    if (den == 0) { q = num < 0 ? 1 : -1; r = num; if (mode == 0) q = (int32_t)q; cnt |= 0x4000; }
    else if (num == INT64_MIN && den == -1) { q = INT64_MIN; r = 0; cnt &= ~0x4000u; }
    else { q = num / den; r = num % den; cnt &= ~0x4000u; }
    cnt &= ~0x8000u; memcpy(io9 + 0x280, &cnt, 4); memcpy(io9 + 0x2A0, &q, 8); memcpy(io9 + 0x2A8, &r, 8);
    uint32_t sc; memcpy(&sc, io9 + 0x2B0, 4); uint64_t sp; memcpy(&sp, io9 + 0x2B8, 8); if (!(sc & 1)) sp &= 0xFFFFFFFFu;
    uint64_t root = (uint64_t)sqrtl((long double)sp); while (root * root > sp) root--; while ((root + 1) * (root + 1) <= sp) root++;
    uint32_t r32 = (uint32_t)root; memcpy(io9 + 0x2B4, &r32, 4); sc &= ~0x8000u; memcpy(io9 + 0x2B0, &sc, 4);
}

/* ---- IO ---- */
static uint32_t io_read(uint32_t a, int size) {
    uint32_t off = a & 0xFFFFFF;
    if (off + (uint32_t)size > sizeof io9) return 0;
    if ((off & ~1u) == 0x006) return rt_line();
    if ((off & ~1u) == 0x004) return (rt_line() >= 192 && rt_line() != 262 ? 1u : 0u) | (io9[4] & 0xB8);
    if (off == 0x180 && size >= 2) return ipc_sync_read(0);
    if (off == 0x184 && size >= 2) return ipc_fifocnt_read(0);
    if (off == 0x1A4 && size == 4) return card_ctrl_read(0);
    if (off == 0x1A0 || off == 0x1A2) return auxspi_read(0, off, size);
    if (off >= 0x100 && off < 0x110) {                           /* timers: counter (low half) and control (high half) */
        uint32_t w = timers_read(0, off & ~3u) | (timers_read(0, (off & ~3u) + 2) << 16);
        return (w >> ((off & 3) * 8)) & (size == 4 ? 0xFFFFFFFFu : size == 2 ? 0xFFFFu : 0xFFu);
    }
    if (off >= 0x600 && off < 0x6A4 && size == 4) return gx_read(off);
    if (off >= 0x280 && off < 0x2C0) math_update();
    if (off == 0x130) { key_reads9++; return 0x03FF & ~host_keys; }
    if (off == 0x247) return wramcnt;
    if (off == 0x204 && size >= 2) return exmemcnt;
    uint32_t v = 0; memcpy(&v, io9 + off, size); return v;
}
static void io_write(uint32_t a, uint32_t v, int size) {
    uint32_t off = a & 0xFFFFFF;
    if (off + (uint32_t)size > sizeof io9) return;
    if (off >= 0x400 && off < 0x600 && size == 4) { if (off < 0x440) gx_write_fifo(v); else gx_write_port(off, v); return; }
    if (off == 0x600 && size == 4) { gx_write_stat(v); return; }
    if (off == 0x180 && size >= 2) { ipc_sync_write(0, v); return; }
    if (off == 0x184 && size >= 2) { ipc_fifocnt_write(0, v); return; }
    if (off == 0x188 && size == 4) { ipc_fifo_send(0, v); return; }
    if ((off == 0x1A0 || off == 0x1A2) && size >= 1) { auxspi_write(0, off, v, size); return; }
    if (off == 0x1A4 && size == 4) { memcpy(io9 + 0x1A4, &v, 4); card_ctrl_write(0, v); return; }
    if (off == 0x204 && size >= 2) { exmemcnt = (uint16_t)v; return; }
    if (off >= 0x100 && off < 0x110 && size >= 2) { static int tl = 30; if (tl-- > 0) fprintf(stderr, "[arm9] timer write off %03X size %d val %08X line %llu\n", off, size, v, (unsigned long long)machine_clock); timers_write(0, off, v, size); return; }
    if (off == 0x247) { wramcnt = v & 3; return; }
    if (off == 0x214 && size == 4) { uint32_t f; memcpy(&f, io9 + 0x214, 4); f &= ~v; memcpy(io9 + 0x214, &f, 4); return; }
    memcpy(io9 + off, &v, size);
    if (off >= 0x23D && off < 0x24A) vpage_ok = 0;
    if (off >= 0xB0 && off < 0xE0) dma_write_hook(0, off, size);
}

HOT uint32_t rd329(uint32_t a) {
    uint8_t *p = mem_ptr(a);
    if (p) { uint32_t v; memcpy(&v, p, 4); return v; }
    if (a == 0x04100000u) return ipc_fifo_recv(0);
    if (a == 0x04100010u) return card_pop_word(0);
    if ((a >> 24) == 4) return io_read(a, 4);
    unmapped("rd32", a, 0); return 0;
}
HOT uint32_t rd169(uint32_t a) {
    if (watch_lo && a >= watch_lo && a < watch_hi) watch_hit(a);
    uint8_t *p = mem_ptr(a);
    if (p) { uint16_t v; memcpy(&v, p, 2); return v; }
    if ((a >> 24) == 4) return io_read(a, 2);
    unmapped("rd16", a, 0); return 0;
}
HOT uint32_t rd89(uint32_t a) {
    if (watch_lo && a >= watch_lo && a < watch_hi) watch_hit(a);
    uint8_t *p = mem_ptr(a);
    if (p) return *p;
    if ((a >> 24) == 4) return io_read(a, 1);
    unmapped("rd8", a, 0); return 0;
}
HOT void wr329(uint32_t a, uint32_t v) {
    if (vw_hi && a >= vw_lo && a < vw_hi) vw_hit(a, v, 4);
    uint8_t *p = mem_ptr(a);
    if (p) { memcpy(p, &v, 4); return; }
    if ((a >> 24) == 4) { io_write(a, v, 4); return; }
    unmapped("wr32", a, v);
}
HOT void wr169(uint32_t a, uint32_t v) {
    if (vw_hi && a >= vw_lo && a < vw_hi) vw_hit(a, v, 2);
    uint8_t *p = mem_ptr(a);
    if (p) { uint16_t h = (uint16_t)v; memcpy(p, &h, 2); return; }
    if ((a >> 24) == 4) { io_write(a, v & 0xFFFF, 2); return; }
    unmapped("wr16", a, v);
}
HOT void wr89(uint32_t a, uint32_t v) {
    if (vw_hi && a >= vw_lo && a < vw_hi) vw_hit(a, v, 1);
    uint8_t *p = mem_ptr(a);
    if (p) { *p = (uint8_t)v; return; }
    if ((a >> 24) == 4) { io_write(a, v & 0xFF, 1); return; }
    unmapped("wr8", a, v);
}
uint32_t a9_rd32(uint32_t a) { return rd329(a); }
uint32_t a9_rd16(uint32_t a) { return rd169(a); }
uint32_t a9_rd8(uint32_t a) { return rd89(a); }
void a9_wr32(uint32_t a, uint32_t v) { wr329(a, v); }
void a9_wr16(uint32_t a, uint32_t v) { wr169(a, v); }
void a9_wr8(uint32_t a, uint32_t v) { wr89(a, v); }
/* the lifted ARM9 code uses these names */
uint32_t bus_rd32(uint32_t a) { return rd329(a); }
uint32_t bus_rd16(uint32_t a) { return rd169(a); }
uint32_t bus_rd8(uint32_t a) { return rd89(a); }
void bus_wr32(uint32_t a, uint32_t v) { wr329(a, v); }
void bus_wr16(uint32_t a, uint32_t v) { wr169(a, v); }
void bus_wr8(uint32_t a, uint32_t v) { wr89(a, v); }
static const BusFns bus9 = { a9_rd32, a9_rd16, a9_wr32, a9_wr16 };

/* ---- CP15 ---- */
uint32_t rt_mrc(Cpu *c, int cp, int op1, int crn, int crm, int op2) {
    (void)c; (void)op1;
    if (cp != 15) return 0;
    if (crn == 0 && crm == 0) return op2 == 1 ? 0x0F0D2112u : 0x41059461u;
    if (crn == 1 && crm == 0) return cp15_ctrl;
    if (crn == 9 && crm == 1) return op2 == 0 ? cp15_dtcm_reg : cp15_itcm_reg;
    return 0;
}
void rt_mrc15_flags(Cpu *c, int cp, int op1, int crn, int crm, int op2) { (void)c; (void)cp; (void)op1; (void)crn; (void)crm; (void)op2; }
void rt_mcr(Cpu *c, int cp, int op1, int crn, int crm, int op2, uint32_t v) {
    (void)c; (void)op1;
    if (cp != 15) return;
    if (crn == 7 && crm == 0 && op2 == 4) { arm9_ctx.halted = 1; arm9_ctx.wait_mask = 0; }   /* wait for interrupt */
    else if (crn == 1 && crm == 0) cp15_ctrl = v;
    else if (crn == 9 && crm == 1 && op2 == 0) {
        cp15_dtcm_reg = v; dtcm_base = v & 0xFFFFF000u; dtcm_size = 512u << ((v >> 1) & 31); if (dtcm_size > 0x4000) dtcm_size = 0x4000;
        arm9_ctx.irq_vec_addr = dtcm_base + 0x3FFC; arm9_ctx.bios_flag_addr = dtcm_base + 0x3FF8;
    } else if (crn == 9 && crm == 1 && op2 == 1) cp15_itcm_reg = v;
}

/* ---- BIOS SWI ---- */
static uint32_t swi_count[0x40], swi_last_lr[0x40];
void rt_swi(Cpu *c, uint32_t num) {
    CpuCtx *x = &arm9_ctx; uint32_t *R = c->r;
    if ((num >> 16) < 0x40) { swi_count[num >> 16]++; swi_last_lr[num >> 16] = R[14]; }
    switch (num >> 16) {
    case 0x03: x->stall = (R[0] * 4) / 5 + 1; break;                /* WaitByLoop: 4 cycles per iteration, ~5 cycles per lifted block */                                            /* WaitByLoop */
    case 0x06: x->halted = 1; x->wait_mask = 0; break;          /* Halt */
    case 0x04: case 0x05: {                                      /* IntrWait / VBlankIntrWait */
        uint32_t flags = (num >> 16) == 5 ? 1u : R[1];
        if ((num >> 16) == 5 || R[0]) { uint32_t f = a9_rd32(x->bios_flag_addr); a9_wr32(x->bios_flag_addr, f & ~flags); }
        x->halted = 1; x->wait_mask = flags; break; }
    case 0x09: {
        int32_t n = (int32_t)R[0], d = (int32_t)R[1]; if (d == 0) d = 1;
        int32_t q = n / d, r = n % d; R[0] = (uint32_t)q; R[1] = (uint32_t)r; R[3] = (uint32_t)(q < 0 ? -q : q); break; }
    case 0x0B: {
        uint32_t src = R[0], dst = R[1], ctl = R[2], n = ctl & 0x1FFFFF; int fill = (ctl >> 24) & 1, w32 = (ctl >> 26) & 1;
        uint32_t fv = 0; if (fill) fv = w32 ? a9_rd32(src) : a9_rd16(src);
        for (uint32_t i = 0; i < n; i++) { if (w32) a9_wr32(dst + i * 4, fill ? fv : a9_rd32(src + i * 4)); else a9_wr16(dst + i * 2, fill ? fv : a9_rd16(src + i * 2)); }
        break; }
    case 0x0C: {
        uint32_t src = R[0], dst = R[1], ctl = R[2], n = ((ctl & 0x1FFFFF) + 7) & ~7u; int fill = (ctl >> 24) & 1;
        uint32_t fv = a9_rd32(src);
        for (uint32_t i = 0; i < n; i++) a9_wr32(dst + i * 4, fill ? fv : a9_rd32(src + i * 4));
        break; }
    default: fprintf(stderr, "[swi] unimplemented ARM9 BIOS call %#x at lr=%08X\n", num >> 16, R[14]); exit(4);
    }
}
void rt_undefined(Cpu *c, uint32_t addr, uint32_t word) { (void)c; fprintf(stderr, "[arm9] undefined instruction %08X at %08X\n", word, addr); exit(5); }

#include "thumb.h"

void rt_dump_state(void) {
    uint16_t v; uint32_t w;
    memcpy(&w, io9 + 0x000, 4); fprintf(stderr, "DISPCNT_A %08X", w);
    memcpy(&w, io9 + 0x1000, 4); fprintf(stderr, "  DISPCNT_B %08X  VRAMCNT A-I:", w);
    for (int i = 0; i < 9; i++) fprintf(stderr, " %02X", io9[0x240 + i]);
    fprintf(stderr, "\nBGCNT_A:"); for (int i = 0; i < 4; i++) { memcpy(&v, io9 + 8 + 2 * i, 2); fprintf(stderr, " %04X", v); }
    fprintf(stderr, "\nIME %u IE %08X IF %08X\n", io9[0x208] & 1, *(uint32_t *)(io9 + 0x210), *(uint32_t *)(io9 + 0x214));
    for (int i = 0; i < 0x40; i++) if (swi_count[i]) fprintf(stderr, "SWI %02X x%u (last lr %08X)\n", i, swi_count[i], swi_last_lr[i]);
    fprintf(stderr, "palA:"); for (int i = 0; i < 12; i++) { uint16_t c; memcpy(&c, pal + 2 * i, 2); fprintf(stderr, " %04X", c); } fprintf(stderr, "\npalB:"); for (int i = 0; i < 12; i++) { uint16_t c; memcpy(&c, pal + 0x400 + 2 * i, 2); fprintf(stderr, " %04X", c); }
    fprintf(stderr, "\nBGCNT_A:"); for (int i = 0; i < 4; i++) { uint16_t c; memcpy(&c, io9 + 8 + 2 * i, 2); fprintf(stderr, " %04X", c); } fprintf(stderr, "  BGCNT_B:"); for (int i = 0; i < 4; i++) { uint16_t c; memcpy(&c, io9 + 0x1008 + 2 * i, 2); fprintf(stderr, " %04X", c); }
    { uint32_t d; memcpy(&d, io9 + 0x1000, 4); fprintf(stderr, "\nDISPCNT_B %08X POWCNT1 %04X\n", d, *(uint16_t *)(io9 + 0x304)); }
    for (int b = 0; b < 4; b++) { static const uint32_t bases[4] = { 0x80000, 0x90000, 0x94000, 0x98000 }; unsigned z = 0; for (unsigned i = 0; i < 0x4000; i++) z += vram[bases[b] + i] != 0; fprintf(stderr, "LCDC bank@%06X nonzero %u first:", 0x6800000 + bases[b], z); for (int i = 0; i < 8; i++) fprintf(stderr, " %02X", vram[bases[b] + 0x4000 * 0 + i]); fprintf(stderr, "\n"); }
    fprintf(stderr, "G block16 colors:"); for (int i = 0; i < 12; i++) { uint16_t c; memcpy(&c, vram + 0x94000 + 0x2000 + 2 * i, 2); fprintf(stderr, " %04X", c); } fprintf(stderr, "\n");
    fprintf(stderr, "bank G nonzero 512-byte blocks:"); for (int blk = 0; blk < 32; blk++) { unsigned z = 0; for (int i = 0; i < 512; i++) z += vram[0x94000 + blk * 512 + i] != 0; if (z) fprintf(stderr, " %d(%u)", blk, z); } fprintf(stderr, "\n");
    unsigned nz = 0; for (unsigned i = 0; i < sizeof vram; i++) nz += vram[i] != 0;
    fprintf(stderr, "non-zero VRAM bytes: %u, palette: ", nz); nz = 0; for (unsigned i = 0; i < sizeof pal; i++) nz += pal[i] != 0; fprintf(stderr, "%u, OAM: ", nz);
    nz = 0; for (unsigned i = 0; i < sizeof oam; i++) nz += oam[i] != 0; fprintf(stderr, "%u\n", nz);
}

void rt_video_state(const uint8_t **io, const uint8_t **p, const uint8_t **v, const uint8_t **o) { *io = io9; *p = pal; build_vview(); *v = vview; *o = oam; }

void rt_find_video(const char *hex) {
    uint8_t pat[32]; int n = 0; for (const char *c = hex; c[0] && c[1] && n < 32; c += 2) { unsigned v; sscanf(c, "%2x", &v); pat[n++] = (uint8_t)v; }
    for (unsigned i = 0; i + n <= sizeof vram; i++) if (!memcmp(vram + i, pat, n)) fprintf(stderr, "VRAM hit at LCDC offset %06X (addr %08X)\n", i, 0x6800000 + i);
    for (unsigned i = 0; i + n <= sizeof pal; i++) if (!memcmp(pal + i, pat, n)) fprintf(stderr, "PAL hit at %03X\n", i);
}

/* snapshots (vview is only a cache, built again from the banks on every use) */
void arm9_snap(Snap *s) {
    cpu_snap(s, &arm9_ctx);
    SNAP(s, itcm); SNAP(s, dtcm); SNAP(s, pal); SNAP(s, vram); SNAP(s, oam); SNAP(s, io9);
    SNAP(s, dtcm_base); SNAP(s, dtcm_size); SNAP(s, cp15_ctrl); SNAP(s, cp15_dtcm_reg); SNAP(s, cp15_itcm_reg);
    vpage_ok = 0;
    SNAP_OK(s, dtcm_size <= sizeof dtcm && !(dtcm_size & 511) && !(dtcm_base & 0xFFF));      /* memory accesses are bounded by these */
}

void arm9_init(void) {
    gx_reset();
    cpu_init(&arm9_ctx, "arm9", 0, arm9_regions, ARM9_NREGIONS, 0x02000800u);
    arm9_ctx.io = io9; arm9_ctx.rd32 = a9_rd32; arm9_ctx.wr32 = a9_wr32; arm9_ctx.thumb = thumb_exec;
    arm9_ctx.irq_vec_addr = dtcm_base + 0x3FFC; arm9_ctx.bios_flag_addr = dtcm_base + 0x3FF8;
    machine_set_bus(0, &bus9);
}
