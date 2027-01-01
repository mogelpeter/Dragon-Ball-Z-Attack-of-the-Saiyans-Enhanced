/* ARM7 side of the machine (built with -DCPU7): memory map, IO, SPI (firmware/touch/power), RTC, sound registers. GPL-3.0-or-later. */
#include "machine.h"
#include "blocks.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "thumb.h"
#include "snapshot.h"

CpuCtx arm7_ctx;
uint8_t *rt_io7(void);
static uint8_t io7[0x1100], wifi_ram[0x2000], wifi_io[0x1000];
uint8_t *rt_io7(void) { return io7; }
static int log_budget = 40;
static void unmapped(const char *what, uint32_t a, uint32_t v) {
    if (log_budget-- > 0) fprintf(stderr, "[arm7 bus] unmapped %s %08X (%08X)\n", what, a, v);
}

/* ---- host input state (touch screen), set by the front end ---- */
int touch_down; int touch_x, touch_y;
uint16_t host_keys, host_ext;                            /* screen coordinates 0..255 / 0..191 */

/* ---- firmware flash image (user settings are read by the SDK at boot) ---- */
static uint8_t fw[0x40000];
static uint16_t crc16(const uint8_t *p, int n, uint16_t init) {
    uint16_t crc = init;
    for (int i = 0; i < n; i++) { crc ^= p[i]; for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1; }
    return crc;
}
static void fw_build(void) {
    memset(fw, 0xFF, sizeof fw);
    fw[0x20] = 0xC0; fw[0x21] = 0x7F;                            /* user settings at 0x3FE00 (offset/8) */
    for (int copy = 0; copy < 2; copy++) {
        uint8_t *u = fw + 0x3FE00 + copy * 0x100;
        memset(u, 0, 0x100);
        u[0] = 5; u[1] = 0;                                      /* version */
        u[2] = 0; u[3] = 1; u[4] = 1;                            /* colour, birthday */
        const char *name = "Goku"; for (int i = 0; name[i]; i++) u[6 + 2 * i] = (uint8_t)name[i];
        u[0x1A] = 4;
        *(uint16_t *)(u + 0x58) = 0x0200; *(uint16_t *)(u + 0x5A) = 0x0200; u[0x5C] = 0x20; u[0x5D] = 0x20;   /* touch calibration */
        *(uint16_t *)(u + 0x5E) = 0x0E00; *(uint16_t *)(u + 0x60) = 0x0A00; u[0x62] = 0xE0; u[0x63] = 0xA0;
        *(uint16_t *)(u + 0x64) = (uint16_t)(rt_language >= 1 && rt_language <= 5 ? rt_language : 1);   /* language: 1 English, 2 French, 3 German, 4 Italian, 5 Spanish */
        *(uint16_t *)(u + 0x72) = crc16(u, 0x70, 0xFFFF);
        u[0x70] = 0; u[0x71] = 0;
    }
}

/* ---- BIOS tables (SWI 0x1A-0x1C return pointers into BIOS ROM). We have no BIOS image, so the tables are regenerated:
   sine = quarter wave (64 x u16), pitch = 2^(i/768) fractional part (768 x u16), volume = the console's table (724 x u8, see below). ---- */
static uint8_t bios7[0x4000];
#define BIOS_SINE 0x1000u
#define BIOS_PITCH 0x1100u
#define BIOS_VOLUME 0x1800u
static void bios_tables(void) {
    for (int i = 0; i < 64; i++) { uint16_t v = (uint16_t)lround(sin(i * 3.14159265358979323846 / 128.0) * 32768.0); memcpy(bios7 + BIOS_SINE + 2 * i, &v, 2); }
    for (int i = 0; i < 768; i++) { uint16_t v = (uint16_t)lround((pow(2.0, i / 768.0) - 1.0) * 65536.0); memcpy(bios7 + BIOS_PITCH + 2 * i, &v, 2); }
    /* The volume table as the console has it: index = 723 + volume in 0.1 dB steps. It is not one smooth curve: the sound
       driver switches the channel's divider to /2 below -6 dB, /4 below -12 dB and /16 below -24 dB, and the table holds the
       value times 2, 4 and 16 in those ranges. With a smooth curve every note under -6 dB came out 2 to 16 times too quiet
       (a note that fades dropped away in steps: sound that cuts in and out). Checked equal to the table of the open-source
       replacement BIOS that melonDS ships (all 724 entries). */
    for (int i = 0; i < 724; i++) {
        double v = 128.0 * (i < 483 ? 16 : i < 603 ? 4 : i < 663 ? 2 : 1) * pow(10.0, (i - 723) / 200.0); long r = lround(v);
        bios7[BIOS_VOLUME + i] = (uint8_t)(r > 127 ? 127 : r);
    }
    bios7[BIOS_VOLUME + 602] = bios7[BIOS_VOLUME + 662] = bios7[BIOS_VOLUME + 722] = 126;
}

/* ---- memory map ---- */
static uint8_t *mem_ptr(uint32_t a) {
    switch (a >> 24) {
    case 0x00: return a < 0x4000 ? bios7 + a : NULL;
    case 0x02: return ram + (a & 0x3FFFFF);
    case 0x03:
        if (a >= 0x03800000u) return wram7 + (a & 0xFFFF);
        switch (wramcnt & 3) {
        case 0: return wram7 + (a & 0xFFFF);
        case 1: return swram + (a & 0x3FFF);
        case 2: return swram + 0x4000 + (a & 0x3FFF);
        default: return swram + (a & 0x7FFF);
        }
    case 0x04: if (a >= 0x04800000u) return NULL; break;
    }
    return NULL;
}

/* ---- SPI ---- */
static uint8_t spi_out; static int spi_step; static uint32_t spi_addr; static uint8_t pm_regs[8]; static int pm_read; static uint8_t pm_idx;
static uint8_t tp_resp[2]; static int tp_n; static int fw_cmd;
static uint8_t spi_exchange(int dev, uint8_t in) {
    if (dev == 0) {                                              /* power management */
        if (spi_step == 0) { pm_idx = in & 7; pm_read = (in & 0x80) != 0; spi_step = 1; return 0; }
        if (pm_read) return pm_regs[pm_idx]; pm_regs[pm_idx] = in; return 0;
    }
    if (dev == 1) {                                              /* firmware flash */
        if (spi_step == 0) { fw_cmd = in; spi_step = 1; spi_addr = 0; return 0; }
        if (fw_cmd == 0x03 || fw_cmd == 0x0B) {
            if (spi_step <= 3) { spi_addr = (spi_addr << 8) | in; spi_step++; return 0; }
            if (fw_cmd == 0x0B && spi_step == 4) { spi_step++; return 0; }
            uint8_t v = fw[spi_addr & 0x3FFFF]; spi_addr++; return v;
        }
        if (fw_cmd == 0x05) return 0;                            /* status: not busy */
        if (fw_cmd == 0x9F) { static const uint8_t id[3] = { 0x20, 0x40, 0x12 }; uint8_t v = id[(spi_step - 1) % 3]; spi_step++; return v; }
        return 0;
    }
    if (dev == 2) {                                              /* touch screen controller */
        if (tp_n > 0) { uint8_t v = tp_resp[2 - tp_n]; tp_n--; if (in & 0x80) goto start; return v; }
    start:
        if (in & 0x80) {
            int ch = (in >> 4) & 7; uint32_t val = 0;
            int x12 = touch_down ? touch_x * 16 : 0, y12 = touch_down ? touch_y * 16 : 0;   /* the calibration above: pixel 32 reads 0x200, 16 a pixel */
            if (ch == 5) val = (uint32_t)x12; else if (ch == 1) val = (uint32_t)y12;
            else if (ch == 3) val = touch_down ? 0x100 : 0; else if (ch == 4) val = touch_down ? 0x800 : 0xFFF; else if (ch == 6) val = 0x800;
            tp_resp[0] = (uint8_t)((val >> 5) & 0x7F); tp_resp[1] = (uint8_t)((val << 3) & 0xF8); tp_n = 2;
        }
        return 0;
    }
    return 0;
}

/* ---- RTC (bit-banged serial) ---- */
static uint8_t rtc_regs_wr; static int rtc_bits, rtc_cmd_done, rtc_byte_i, rtc_reg, rtc_read; static uint8_t rtc_cmd, rtc_shift; static uint8_t rtc_tx[8]; static int rtc_tx_len; static int rtc_out_bit;
static uint8_t bcd(int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
/* what the clock shows at PC time `host`; NULL for a time the C library has no calendar date for */
static struct tm *rtc_calendar(time_t host) {
    /* DBZ_RTC=<unix time>: a fixed clock that runs with the emulated time (263 lines a frame, ~59.83 frames a second), so a run with
       the same input is the same every time (the game reads the clock, e.g. at the start of a battle) */
    static int fixed = -1; static long long base;
    if (fixed < 0) { const char *e = getenv("DBZ_RTC"); fixed = e && *e; if (fixed) base = atoll(e); }
    if (!fixed) return localtime(&host);
    time_t t = (time_t)(base + (long long)(machine_clock / (263ull * 60ull)));
    return gmtime(&t);
}
/* the same as the game counts it: seconds since 2000-01-01 (0: before that) */
static uint32_t rtc_seconds(time_t host) {
    struct tm *tm = rtc_calendar(host); if (!tm || tm->tm_year < 100) return 0;
    uint32_t y = (uint32_t)tm->tm_year - 100, days = y * 365 + (y + 3) / 4 + (uint32_t)tm->tm_yday;
    return days * 86400 + (uint32_t)(tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec);
}
/* The game's play time is "clock now - start time", so a loaded snapshot would count all the time since it was taken: the start time is moved
   along. `taken` = PC time of the snapshot. Snapshots up to 0.6.3 (old_clock) were made while the time-only read answered 00:00:00: their
   start time counts from midnight, and their play time is what a save in that session would have written. */
void arm7_playtime_loaded(int64_t taken, int old_clock) {
    uint8_t *p = ram + (memcmp(ram + 0x3FFE00 + 0xC, "BRPE", 4) ? 0x09F7DC : 0x09F91C);   /* the start time: EU 0209F7DC, USA 0209F91C */
    uint32_t start; memcpy(&start, p, 4); if (!start) return;                              /* no game started yet */
    uint32_t then = rtc_seconds((time_t)taken), now = rtc_seconds(time(NULL)); if (!then || !now) return;
    start = old_clock ? now - (then - then % 86400 - start) : start + (now - then);
    memcpy(p, &start, 4);
}
static void rtc_load(int reg) {
    struct tm *tm = rtc_calendar(time(NULL));
    memset(rtc_tx, 0, sizeof rtc_tx); rtc_tx_len = 1;
    if (reg == 2) { rtc_tx[0] = bcd(tm->tm_year % 100); rtc_tx[1] = bcd(tm->tm_mon + 1); rtc_tx[2] = bcd(tm->tm_mday); rtc_tx[3] = bcd(tm->tm_wday); rtc_tx[4] = bcd(tm->tm_hour); rtc_tx[5] = bcd(tm->tm_min); rtc_tx[6] = bcd(tm->tm_sec); rtc_tx_len = 7; }
    /* 3 = time only (command 0x67). The game takes its "now" for the play time from it. */
    else if (reg == 3) { rtc_tx[0] = bcd(tm->tm_hour); rtc_tx[1] = bcd(tm->tm_min); rtc_tx[2] = bcd(tm->tm_sec); rtc_tx_len = 3; }
    else if (reg == 0) { rtc_tx[0] = 0x40; }                    /* status1: 24 hour mode */
}
static uint8_t rtc_last;                                         /* the last value written to the RTC register */
static uint32_t rtc_io(uint32_t v, int write) {
#define last rtc_last
    if (!write) { uint8_t r = last & ~1; if (!(last & 0x10) && rtc_read && rtc_cmd_done) r |= (uint8_t)rtc_out_bit; return r; }
    uint8_t prev = last; last = (uint8_t)v;
    int cs = (v >> 2) & 1, pcs = (prev >> 2) & 1, sck = (v >> 1) & 1, psck = (prev >> 1) & 1;
    if (cs && !pcs) { rtc_bits = 0; rtc_cmd_done = 0; rtc_byte_i = 0; rtc_shift = 0; }
    if (!cs) return 0;
    if (sck && !psck) {
        if (!rtc_cmd_done) {                                     /* command byte, MSB first: 0110 rrr R */
            if (v & 0x10) { rtc_shift = (uint8_t)((rtc_shift << 1) | (v & 1)); if (++rtc_bits == 8) { rtc_cmd = rtc_shift; rtc_reg = (rtc_cmd >> 1) & 7; rtc_read = rtc_cmd & 1; rtc_cmd_done = 1; rtc_bits = 0; rtc_byte_i = 0; if (rtc_read) { rtc_load(rtc_reg); rtc_out_bit = rtc_tx[0] & 1; } } }
        } else if (rtc_read) {                                   /* data bytes out, LSB first */
            if (++rtc_bits == 8) { rtc_bits = 0; rtc_byte_i++; }
            rtc_out_bit = rtc_byte_i < rtc_tx_len ? (rtc_tx[rtc_byte_i] >> rtc_bits) & 1 : 0;
        }
    }
    return 0;
#undef last
}

/* ---- IO ---- */
static uint32_t io_read(uint32_t a, int size) {
    uint32_t off = a & 0xFFFFFF;
    if (off + (uint32_t)size > sizeof io7) return 0;
    if ((off & ~1u) == 0x006) return rt_line();
    if ((off & ~1u) == 0x004) return (rt_line() >= 192 && rt_line() != 262 ? 1u : 0u) | (io7[4] & 0xB8);
    if (off == 0x130) { key_reads7++; return 0x03FF & ~host_keys; }                /* KEYINPUT (active low) */
    if (off == 0x136) return 0x007F & ~(host_ext & 3) & ~(touch_down ? 0x40 : 0);   /* EXTKEYIN: X/Y, pen, lid open */
    if (off == 0x138) return rtc_io(0, 0);
    if (off == 0x180 && size >= 2) return ipc_sync_read(1);
    if (off == 0x184 && size >= 2) return ipc_fifocnt_read(1);
    if (off == 0x1C0 && size >= 2) return io7[0x1C0] | (io7[0x1C1] << 8);
    if (off == 0x1C2) return spi_out;
    if (off >= 0x100 && off < 0x110) {                           /* timers: counter (low half) and control (high half) */
        uint32_t w = timers_read(1, off & ~3u) | (timers_read(1, (off & ~3u) + 2) << 16);
        return (w >> ((off & 3) * 8)) & (size == 4 ? 0xFFFFFFFFu : size == 2 ? 0xFFFFu : 0xFFu);
    }
    if (off == 0x241) return wramcnt;
    if (off == 0x204 && size >= 2) return exmemcnt;
    if (off == 0x1A4 && size == 4) return card_ctrl_read(1);
    if (off == 0x1A0 || off == 0x1A2) return auxspi_read(1, off, size);
    uint32_t v = 0; memcpy(&v, io7 + off, size); return v;
}
static void io_write(uint32_t a, uint32_t v, int size) {
    uint32_t off = a & 0xFFFFFF;
    if (off + (uint32_t)size > sizeof io7) return;
    if (off >= 0x400 && off < 0x410 && 0) { static int n; if (n++ < 40) fprintf(stderr, "[snd] wr off %03X size %d val %08X pc %08X\n", off, size, v, arm7_ctx.trace[(arm7_ctx.trace_i + 1023) % 1024]); }
    if (off == 0x138) { rtc_io(v, 1); return; }
    if (off == 0x180 && size >= 2) { ipc_sync_write(1, v); return; }
    if (off == 0x184 && size >= 2) { ipc_fifocnt_write(1, v); return; }
    if (off == 0x188 && size == 4) { ipc_fifo_send(1, v); return; }
    if ((off == 0x1A0 || off == 0x1A2) && size >= 1) { auxspi_write(1, off, v, size); return; }
    if (off == 0x1A4 && size == 4) { memcpy(io7 + 0x1A4, &v, 4); card_ctrl_write(1, v); return; }
    if (off >= 0x100 && off < 0x110 && size >= 2) { timers_write(1, off, v, size); return; }
    if (off == 0x1C0 && size >= 2) {
        uint32_t cnt = v & 0xCF03;
        io7[0x1C0] = (uint8_t)cnt; io7[0x1C1] = (uint8_t)(cnt >> 8);
        if (!(v & 0x8000)) spi_step = 0;                       /* bus off. Without "hold" the chip is let go after the next byte, not now */
        return;
    }
    if (off == 0x1C2) {
        uint32_t cnt = io7[0x1C0] | (io7[0x1C1] << 8);
        if (cnt & 0x8000) {
            spi_out = spi_exchange((cnt >> 8) & 3, (uint8_t)v);
            if (!(cnt & 0x800)) spi_step = 0, tp_n = tp_n;       /* chip select released */
            if (cnt & 0x4000) irq_raise(1, 1u << 23);
        }
        return;
    }
    if (off == 0x214 && size == 4) { uint32_t f; memcpy(&f, io7 + 0x214, 4); f &= ~v; memcpy(io7 + 0x214, &f, 4); return; }
    if (off >= 0x400 && off < 0x500) {                           /* sound channel registers: tell the mixer when a channel is switched off or on */
        uint32_t n = (off - 0x400) >> 4, o, w; memcpy(&o, io7 + 0x400 + n * 16, 4);
        memcpy(io7 + off, &v, size); memcpy(&w, io7 + 0x400 + n * 16, 4);
        if ((o ^ w) & 0x80000000u) audio_key((int)n, (int)(w >> 31));
        return;
    }
    memcpy(io7 + off, &v, size);
    if (off >= 0xB0 && off < 0xE0) dma_write_hook(1, off, size);
}

uint32_t a7_rd32(uint32_t a) {
    uint8_t *p = mem_ptr(a);
    if (p) { uint32_t v; memcpy(&v, p, 4); return v; }
    if (a == 0x04100000u) return ipc_fifo_recv(1);
    if (a == 0x04100010u) return card_pop_word(1);
    if ((a >> 24) == 4) { if (a >= 0x04800000u) return 0; return io_read(a, 4); }
    if (a < 0x4000) return 0;                                    /* ARM7 BIOS: not available */
    unmapped("rd32", a, 0); return 0;
}
uint32_t a7_rd16(uint32_t a) {
    uint8_t *p = mem_ptr(a);
    if (p) { uint16_t v; memcpy(&v, p, 2); return v; }
    if ((a >> 24) == 4) { if (a >= 0x04800000u) { uint32_t o = a & 0xFFFFF; if (o >= 0x8000 && o < 0xA000) { uint16_t v; memcpy(&v, wifi_ram + (o - 0x8000), 2); return v; } if (o < 0x1000) { uint16_t v; memcpy(&v, wifi_io + o, 2); return v; } return 0; } return io_read(a, 2); }
    if (a < 0x4000) return 0;
    unmapped("rd16", a, 0); return 0;
}
uint32_t a7_rd8(uint32_t a) {
    uint8_t *p = mem_ptr(a);
    if (p) return *p;
    if ((a >> 24) == 4) { if (a >= 0x04800000u) return 0; return io_read(a, 1); }
    if (a < 0x4000) return 0;
    unmapped("rd8", a, 0); return 0;
}
void a7_wr32(uint32_t a, uint32_t v) {
    uint8_t *p = mem_ptr(a);
    if (p) { memcpy(p, &v, 4); return; }
    if ((a >> 24) == 4) { if (a < 0x04800000u) io_write(a, v, 4); return; }
    unmapped("wr32", a, v);
}
void a7_wr16(uint32_t a, uint32_t v) {
    uint8_t *p = mem_ptr(a);
    if (p) { uint16_t h = (uint16_t)v; memcpy(p, &h, 2); return; }
    if ((a >> 24) == 4) {
        if (a >= 0x04800000u) { uint32_t o = a & 0xFFFFF; uint16_t h = (uint16_t)v; if (o >= 0x8000 && o < 0xA000) memcpy(wifi_ram + (o - 0x8000), &h, 2); else if (o < 0x1000) memcpy(wifi_io + o, &h, 2); return; }
        io_write(a, v & 0xFFFF, 2); return;
    }
    unmapped("wr16", a, v);
}
void a7_wr8(uint32_t a, uint32_t v) {
    uint8_t *p = mem_ptr(a);
    if (p) { *p = (uint8_t)v; return; }
    if ((a >> 24) == 4) { if (a < 0x04800000u) io_write(a, v & 0xFF, 1); return; }
    unmapped("wr8", a, v);
}
static uint32_t rd16_adapter(uint32_t a) { return a7_rd16(a); }
static void wr16_adapter(uint32_t a, uint32_t v) { a7_wr16(a, v); }
static const BusFns bus7 = { a7_rd32, rd16_adapter, a7_wr32, wr16_adapter };

/* ---- system ---- */
uint32_t a7_mrc(Cpu *c, int cp, int op1, int crn, int crm, int op2) { (void)c; (void)cp; (void)op1; (void)crn; (void)crm; (void)op2; return 0; }
void a7_mrc15_flags(Cpu *c, int cp, int op1, int crn, int crm, int op2) { (void)c; (void)cp; (void)op1; (void)crn; (void)crm; (void)op2; }
void a7_mcr(Cpu *c, int cp, int op1, int crn, int crm, int op2, uint32_t v) { (void)c; (void)cp; (void)op1; (void)crn; (void)crm; (void)op2; (void)v; }
void a7_undefined(Cpu *c, uint32_t addr, uint32_t word) { (void)c; fprintf(stderr, "[arm7] undefined instruction %08X at %08X\n", word, addr); exit(5); }
void a7_swi(Cpu *c, uint32_t num) {
    CpuCtx *x = &arm7_ctx; uint32_t *R = c->r;
    switch (num >> 16) {
    case 0x03: x->stall = (R[0] * 4) / 5 + 1; break;                /* WaitByLoop: 4 cycles per iteration, ~5 cycles per lifted block */
    case 0x06: x->halted = 1; x->wait_mask = 0; break;
    case 0x04: case 0x05: {
        uint32_t flags = (num >> 16) == 5 ? 1u : R[1];
        if ((num >> 16) == 5 || R[0]) { uint32_t f = a7_rd32(x->bios_flag_addr); a7_wr32(x->bios_flag_addr, f & ~flags); }
        x->halted = 1; x->wait_mask = flags; break; }
    case 0x09: { int32_t n = (int32_t)R[0], d = (int32_t)R[1]; if (d == 0) d = 1; int32_t q = n / d, r = n % d; R[0] = (uint32_t)q; R[1] = (uint32_t)r; R[3] = (uint32_t)(q < 0 ? -q : q); break; }
    case 0x0E: {                                                 /* GetCRC16(initial, data, bytes) */
        uint16_t crc = (uint16_t)R[0]; for (uint32_t i = 0; i < R[2]; i++) { crc ^= (uint8_t)a7_rd8(R[1] + i); for (int b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1; }
        R[0] = crc; break; }
    case 0x0B: {
        uint32_t src = R[0], dst = R[1], ctl = R[2], n = ctl & 0x1FFFFF; int fill = (ctl >> 24) & 1, w32 = (ctl >> 26) & 1;
        uint32_t fv = 0; if (fill) fv = w32 ? a7_rd32(src) : a7_rd16(src);
        for (uint32_t i = 0; i < n; i++) { if (w32) a7_wr32(dst + i * 4, fill ? fv : a7_rd32(src + i * 4)); else a7_wr16(dst + i * 2, fill ? fv : a7_rd16(src + i * 2)); }
        break; }
    case 0x1A: { uint16_t v; memcpy(&v, bios7 + BIOS_SINE + 2 * (R[0] & 63), 2); R[0] = v; break; }       /* GetSineTable(index) -> value */
    case 0x1B: { uint32_t i = R[0] > 767 ? 767 : R[0]; uint16_t v; memcpy(&v, bios7 + BIOS_PITCH + 2 * i, 2); R[0] = v; break; }   /* GetPitchTable(index) -> value */
    case 0x1C: R[0] = bios7[BIOS_VOLUME + (R[0] > 723 ? 723 : R[0])]; break;      /* GetVolumeTable(index) -> value */
    default: fprintf(stderr, "[swi] unimplemented ARM7 BIOS call %#x at lr=%08X\n", num >> 16, R[14]); exit(4);
    }
}

/* snapshots (the BIOS tables are made the same at every start; the firmware is kept: it holds the language) */
void arm7_snap(Snap *s) {
    cpu_snap(s, &arm7_ctx);
    SNAP(s, io7); SNAP(s, wifi_ram); SNAP(s, wifi_io); SNAP(s, fw);
    SNAP(s, spi_out); SNAP(s, spi_step); SNAP(s, spi_addr); SNAP(s, pm_regs); SNAP(s, pm_read); SNAP(s, pm_idx); SNAP(s, tp_resp); SNAP(s, tp_n); SNAP(s, fw_cmd);
    SNAP(s, rtc_regs_wr); SNAP(s, rtc_bits); SNAP(s, rtc_cmd_done); SNAP(s, rtc_byte_i); SNAP(s, rtc_reg); SNAP(s, rtc_read); SNAP(s, rtc_cmd); SNAP(s, rtc_shift);
    SNAP(s, rtc_tx); SNAP(s, rtc_tx_len); SNAP(s, rtc_out_bit); SNAP(s, rtc_last);
    SNAP_OK(s, tp_n >= 0 && tp_n <= 2 && pm_idx < 8 && rtc_tx_len >= 0 && rtc_tx_len <= (int)sizeof rtc_tx && rtc_byte_i >= 0 && rtc_byte_i < 0x1000000 && rtc_bits >= 0 && rtc_bits < 8 && spi_step >= 0 && spi_step < 0x1000000);
}

void arm7_init(void) {
    fw_build(); bios_tables();
    memcpy(ram + 0x3FFC80, fw + 0x3FE00, 0x70);                  /* what the firmware boot leaves at 0x027FFC80: the owner info / settings (the game reads its language there) */
    cpu_init(&arm7_ctx, "arm7", 1, arm7_regions, ARM7_NREGIONS, 0x02380000u);
    arm7_ctx.io = io7; arm7_ctx.rd32 = a7_rd32; arm7_ctx.wr32 = a7_wr32; arm7_ctx.thumb = thumb_exec;
    arm7_ctx.irq_vec_addr = 0x0380FFFCu; arm7_ctx.bios_flag_addr = 0x0380FFF8u;
    machine_set_bus(1, &bus7);
}
