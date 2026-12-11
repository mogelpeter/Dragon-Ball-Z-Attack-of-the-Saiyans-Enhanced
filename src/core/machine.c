/* Shared machine state: RAM, IPC sync/FIFO between the CPUs, interrupts, timers, DMA, scanline clock. */
#include "machine.h"
#include "mods.h"
#include "snapshot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_WRITE_THROUGH 8
#endif

uint8_t ram[0x400000];
uint8_t swram[0x8000];
uint8_t wram7[0x10000];
uint8_t wramcnt;
uint8_t cheat_shift[3];                   /* cheat hooks in the lifted ARM9 code: experience and AP gain are shifted left by this much */
uint64_t machine_clock;
/* the experience / AP multiplier cheats (hooks in the lifted ARM9 code): the gain shifted left, saturated so a total never wraps around */
uint32_t rt_cheat_add(uint32_t a, uint32_t b, unsigned shift) {
    if (!shift) return a + b;
    uint64_t r = (uint64_t)a + ((uint64_t)b << (shift & 31));
    if (r > 0x7FFFFFFFu) r = a + b > 0x7FFFFFFFu || a > 0x7FFFFFFFu ? (uint64_t)(uint32_t)(a + b) : 0x7FFFFFFFu;
    return (uint32_t)r;
}

static const BusFns *bus[2];
void machine_set_bus(int cpu, const BusFns *b) { bus[cpu] = b; }

uint32_t rt_line(void) { return (uint32_t)(machine_clock % 263); }

static uint8_t *io_of(int cpu) { return cpu_ctx[cpu]->io; }
void irq_raise(int cpu, uint32_t bit) {
    uint8_t *io = io_of(cpu); uint32_t f; memcpy(&f, io + 0x214, 4); f |= bit; memcpy(io + 0x214, &f, 4);
}

/* ---- IPC sync ---- */
static uint8_t sync_out[2], sync_irq_en[2];
uint32_t ipc_sync_read(int cpu) { return (sync_out[1 - cpu] & 0xFu) | ((uint32_t)sync_out[cpu] << 8) | ((uint32_t)sync_irq_en[cpu] << 14); }
void ipc_sync_write(int cpu, uint32_t v) {
    sync_out[cpu] = (v >> 8) & 0xF; sync_irq_en[cpu] = (v >> 14) & 1;
    if ((v & 0x2000) && sync_irq_en[1 - cpu]) irq_raise(1 - cpu, 1u << 16);
}

/* ---- IPC FIFO: q[i] is written by CPU i and read by the other CPU ---- */
static uint32_t q[2][16]; static int qn[2]; static uint32_t last_read[2];
static uint8_t cnt_send_irq[2], cnt_recv_irq[2], cnt_enable[2], cnt_err[2];
uint32_t ipc_fifocnt_read(int cpu) {
    int o = 1 - cpu;
    return (qn[cpu] == 0 ? 1u : 0) | (qn[cpu] == 16 ? 2u : 0) | ((uint32_t)cnt_send_irq[cpu] << 2) |
           (qn[o] == 0 ? 0x100u : 0) | (qn[o] == 16 ? 0x200u : 0) | ((uint32_t)cnt_recv_irq[cpu] << 10) | ((uint32_t)cnt_err[cpu] << 14) | ((uint32_t)cnt_enable[cpu] << 15);
}
void ipc_fifocnt_write(int cpu, uint32_t v) {
    int o = 1 - cpu;
    uint8_t s_irq = (v >> 2) & 1, r_irq = (v >> 10) & 1;
    if (s_irq && !cnt_send_irq[cpu] && qn[cpu] == 0) irq_raise(cpu, 1u << 17);
    if (r_irq && !cnt_recv_irq[cpu] && qn[o] > 0) irq_raise(cpu, 1u << 18);
    cnt_send_irq[cpu] = s_irq; cnt_recv_irq[cpu] = r_irq; cnt_enable[cpu] = (v >> 15) & 1;
    if (v & 0x4000) cnt_err[cpu] = 0;
    if (v & 8) qn[cpu] = 0;                                      /* clear own send FIFO */
}
static int ipc_log = 0;
uint32_t ipc_tag_count[2][32];
void ipc_fifo_send(int cpu, uint32_t v) {
    int o = 1 - cpu;
    ipc_tag_count[cpu][v & 31]++;
    if (ipc_log-- > 0) fprintf(stderr, "[ipc] line %llu ARM%d -> ARM%d %08X (tag %u err %u data %06X)\n", (unsigned long long)machine_clock, cpu ? 7 : 9, cpu ? 9 : 7, v, v & 31, (v >> 5) & 1, v >> 6);
    if (!cnt_enable[cpu]) return;
    if (qn[cpu] >= 16) { cnt_err[cpu] = 1; return; }
    q[cpu][qn[cpu]++] = v;
    if (qn[cpu] == 1 && cnt_recv_irq[o]) irq_raise(o, 1u << 18);
}
uint32_t ipc_fifo_recv(int cpu) {
    int o = 1 - cpu;
    if (!cnt_enable[cpu]) return last_read[cpu];
    if (qn[o] == 0) { cnt_err[cpu] = 1; return last_read[cpu]; }
    uint32_t v = q[o][0]; memmove(q[o], q[o] + 1, (size_t)(qn[o] - 1) * 4); qn[o]--;
    last_read[cpu] = v;
    if (qn[o] == 0 && cnt_send_irq[o]) irq_raise(o, 1u << 17);
    return v;
}

/* ---- timers ---- */
static uint16_t t_reload[2][4], t_cnt[2][4], t_ctrl[2][4]; static uint32_t t_acc[2][4];
static const uint32_t t_div[4] = { 1, 64, 256, 1024 };
uint32_t timers_read(int cpu, uint32_t off) {
    int t = (off - 0x100) / 4;
    return (off & 2) ? t_ctrl[cpu][t] : t_cnt[cpu][t];
}
void timers_write(int cpu, uint32_t off, uint32_t v, int size) {
    int t = (off - 0x100) / 4;
    if (size == 4) { timers_write(cpu, off, v & 0xFFFF, 2); timers_write(cpu, off + 2, v >> 16, 2); return; }
    if (off & 2) {
        if ((v & 0x80) && !(t_ctrl[cpu][t] & 0x80)) { t_cnt[cpu][t] = t_reload[cpu][t]; t_acc[cpu][t] = 0; }
        t_ctrl[cpu][t] = (uint16_t)v;
    } else t_reload[cpu][t] = (uint16_t)v;
}
static void timer_overflow(int cpu, int t) {
    t_cnt[cpu][t] = t_reload[cpu][t];
    if (t_ctrl[cpu][t] & 0x40) irq_raise(cpu, 1u << (3 + t));
    if (t < 3 && (t_ctrl[cpu][t + 1] & 0x84) == 0x84) { if (++t_cnt[cpu][t + 1] == 0) timer_overflow(cpu, t + 1); }
}
void timers_tick(int cpu, uint32_t cycles) {
    for (int t = 0; t < 4; t++) {
        uint16_t ctl = t_ctrl[cpu][t];
        if (!(ctl & 0x80) || (ctl & 4)) continue;
        t_acc[cpu][t] += cycles;
        uint32_t d = t_div[ctl & 3], ticks = t_acc[cpu][t] / d;
        t_acc[cpu][t] %= d;
        while (ticks) {
            uint32_t room = 0x10000u - t_cnt[cpu][t];
            if (ticks < room) { t_cnt[cpu][t] += (uint16_t)ticks; break; }
            ticks -= room; t_cnt[cpu][t] = 0; timer_overflow(cpu, t);
        }
    }
}

/* ---- DMA ---- */
static void dma_run(int cpu, int ch) {
    uint8_t *io = io_of(cpu);
    uint32_t base = 0xB0 + ch * 12, sad, dad, cnt;
    memcpy(&sad, io + base, 4); memcpy(&dad, io + base + 4, 4); memcpy(&cnt, io + base + 8, 4);
    uint32_t mask = cpu == 0 ? 0x1FFFFFu : (ch == 3 ? 0xFFFFu : 0x3FFFu);
    uint32_t n = cnt & mask; if (!n) n = mask + 1;
    int w32 = (cnt >> 26) & 1, dinc = (cnt >> 21) & 3, sinc = (cnt >> 23) & 3, step = w32 ? 4 : 2;
    if (cpu == 0 && dinc == 0 && sinc == 0) rt_text_note_dma(sad, dad, n * (uint32_t)step);       /* HD text: which RAM canvas feeds which VRAM */
    const BusFns *b = bus[cpu];
    for (uint32_t i = 0; i < n; i++) {
        if (w32) b->wr32(dad, b->rd32(sad)); else b->wr16(dad, b->rd16(sad));
        sad += sinc == 0 ? step : sinc == 1 ? -step : 0;
        dad += (dinc == 0 || dinc == 3) ? step : dinc == 1 ? -step : 0;
    }
    memcpy(io + base, &sad, 4); memcpy(io + base + 4, &dad, 4);
    if ((cnt >> 25) & 1) { /* repeat bit only matters for timed transfers */ }
    cnt &= ~0x80000000u;                                         /* finished */
    memcpy(io + base + 8, &cnt, 4);
    if (cnt & 0x40000000u) irq_raise(cpu, 1u << (8 + ch));
}
static int dma_timing(int cpu, uint32_t cnt) { return cpu == 0 ? (int)((cnt >> 27) & 7) : (int)((cnt >> 28) & 3); }
void dma_write_hook(int cpu, uint32_t off, int size) {
    uint8_t *io = io_of(cpu);
    for (int ch = 0; ch < 4; ch++) {
        uint32_t cnt_off = 0xB8 + ch * 12;
        if (off + (uint32_t)size > cnt_off + 2 && off <= cnt_off + 3) {
            uint32_t cnt; memcpy(&cnt, io + cnt_off, 4);
            int t = dma_timing(cpu, cnt);
            if ((cnt & 0x80000000u) && (t == 0 || (cpu == 0 && t == 7))) dma_run(cpu, ch);   /* timing 7 = geometry FIFO: the FIFO never fills, so run at once */
        }
    }
}
void dma_card_trigger(int cpu, uint32_t words) {                 /* DMA timing "game card data ready" (ARM9: 5, ARM7: 2) */
    uint8_t *io = io_of(cpu);
    for (int ch = 0; ch < 4; ch++) {
        uint32_t base = 0xB0 + ch * 12, dad, cnt;
        memcpy(&dad, io + base + 4, 4); memcpy(&cnt, io + base + 8, 4);
        if (!(cnt & 0x80000000u) || dma_timing(cpu, cnt) != (cpu == 0 ? 5 : 2)) continue;
        int dinc = (cnt >> 21) & 3;
        for (uint32_t i = 0; i < words; i++) { bus[cpu]->wr32(dad, card_pop_word(cpu)); dad += (dinc == 0 || dinc == 3) ? 4 : dinc == 1 ? (uint32_t)-4 : 0; }
        memcpy(io + base + 4, &dad, 4);
        if (!((cnt >> 25) & 1)) { cnt &= ~0x80000000u; memcpy(io + base + 8, &cnt, 4); if (cnt & 0x40000000u) irq_raise(cpu, 1u << (8 + ch)); }
        break;
    }
}
static void dma_trigger_vblank(int cpu) {
    uint8_t *io = io_of(cpu);
    for (int ch = 0; ch < 4; ch++) {
        uint32_t cnt; memcpy(&cnt, io + 0xB8 + ch * 12, 4);
        if ((cnt & 0x80000000u) && dma_timing(cpu, cnt) == 1) { uint32_t keep = cnt & (1u << 25); dma_run(cpu, ch); if (keep) { cnt |= 0x80000000u; memcpy(io + 0xB8 + ch * 12, &cnt, 4); } }
    }
}

/* ---- scanline clock ---- */
void machine_tick(void) {
    machine_clock++;
    audio_tick();
    uint32_t line = rt_line();
    if (line == 192) { gx_vblank(); if (gx_irq_mode()) irq_raise(0, 1u << 21); }
    if (line == 215) gx_render_line();                           /* the 3D picture is drawn 48 lines ahead of the display (gx.c) */
    for (int cpu = 0; cpu < 2; cpu++) {
        uint8_t *io = io_of(cpu);
        uint8_t ds = io[4];
        if (line == 192) { if (ds & 0x08) irq_raise(cpu, 1u); dma_trigger_vblank(cpu); }
        if (line < 192 && (ds & 0x10)) irq_raise(cpu, 2u);
        if ((ds & 0x20) && line == ((uint32_t)io[5] | ((ds & 0x80) ? 0x100u : 0))) irq_raise(cpu, 4u);
        timers_tick(cpu, 2130);
    }
}

/* ---- game card (ROM image read from a host file); EXMEMCNT bit 11 selects the owning CPU ---- */
uint16_t exmemcnt;
static FILE *rom_file;
void rt_card_set_rom(FILE *f) { rom_file = f; }
static uint8_t card_buf[0x4000]; static uint32_t card_len, card_pos, card_ctl_shadow; static int card_busy, card_cpu;
static int card_owner(void) { return (exmemcnt >> 11) & 1; }
static void card_irq_done(void) { if (io_of(card_cpu)[0x1A1] & 0x40) irq_raise(card_cpu, 1u << 19); }
uint32_t card_ctrl_read(int cpu) {
    if (cpu != card_owner()) return 0;
    uint32_t v = card_ctl_shadow & 0x7F7FFFFFu;
    if (card_busy) { v |= 0x80000000u; if (card_pos < card_len) v |= 0x00800000u; }
    return v;
}
uint32_t card_pop_word(int cpu) {
    uint32_t v = 0; (void)cpu;
    if (card_pos < card_len) { memcpy(&v, card_buf + card_pos, 4); card_pos += 4; if (card_pos >= card_len) { card_busy = 0; card_irq_done(); } }
    return v;
}
void card_ctrl_write(int cpu, uint32_t ctrl) {
    if (cpu != card_owner()) return;
    if (!(ctrl & 0x80000000u)) { card_ctl_shadow = ctrl; return; }
    static const uint32_t sizes[8] = { 0, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 4 };
    const uint8_t *cmd = io_of(cpu) + 0x1A8;
    uint32_t len = sizes[(ctrl >> 24) & 7];
    card_cpu = cpu; card_ctl_shadow = ctrl & ~0x80000000u; card_pos = 0; card_len = len;
    memset(card_buf, 0xFF, sizeof card_buf);
    if (cmd[0] == 0xB7 || cmd[0] == 0xB9) {
        uint32_t addr = ((uint32_t)cmd[1] << 24) | ((uint32_t)cmd[2] << 16) | ((uint32_t)cmd[3] << 8) | cmd[4];
        if (addr < 0x8000) addr = 0x8000 + (addr & 0x1FF);           /* normal-mode reads below 0x8000 are redirected */
        { static int lg = -1; if (lg < 0) lg = getenv("DBZ_CARDLOG") != NULL; if (lg) fprintf(stderr, "[card] cpu%d read %08X len %X clock %llu\n", cpu, addr, len, (unsigned long long)machine_clock); }
        if (rom_file && len) {
            uint32_t base = addr & ~0xFFFu, off = addr & 0xFFFu;
            if (len > 0x1000) { fseek(rom_file, (long)addr, SEEK_SET); if (fread(card_buf, 1, len, rom_file) != len) {} rt_mods_overlay(addr, card_buf, len); }
            else {
                static uint8_t page[0x1000]; memset(page, 0xFF, sizeof page);
                fseek(rom_file, (long)base, SEEK_SET); if (fread(page, 1, 0x1000, rom_file) == 0) {}
                rt_mods_overlay(base, page, 0x1000);                         /* mods: patched file table, replaced files past the ROM's end */
                for (uint32_t i = 0; i < len; i++) card_buf[i] = page[(off + i) & 0xFFF];
            }
        }
    } else if (cmd[0] == 0x90 || cmd[0] == 0xB8) {
        uint32_t id = 0x00000FC2; for (uint32_t i = 0; i + 4 <= len; i += 4) memcpy(card_buf + i, &id, 4);
    } else if (len) fprintf(stderr, "[card] unhandled command %02X\n", cmd[0]);
    card_busy = len != 0;
    if (!len) card_irq_done(); else dma_card_trigger(cpu, len / 4);
}

/* ---- backup memory on the game card's serial bus (AUXSPI): 64 KiB EEPROM with 16-bit addressing ---- */
#define EE_SIZE 0x10000u
static uint8_t eeprom[EE_SIZE]; static int ee_loaded; static const char *ee_path;
static uint16_t aux_cnt; static uint8_t aux_out;
static int ee_step; static uint8_t ee_cmd, ee_wel; static uint32_t ee_addr; static int ee_dirty;
static unsigned ee_idle = 1000;                /* frames since the game last wrote a byte of its save */
static int ee_disk_broken;                     /* file slots that were already broken in the file on disk (bit per slot) */
int rt_save_refused;                           /* a flush was refused because it would have broken a saved game (see rt_eeprom_flush) */

/* The game's save (8 KiB at the start of the EEPROM): 4 blocks of 0x800 bytes, two copies (A / B) of each of the two save files. A block starts
   with "mDBZ", +4 a write counter, +8 a checksum, +0xC the file (0, 1; 0xFF = empty), +0xD the format (3). The checksum (the game's own code at
   0x0204E968): CRC-32 of bytes 0x10..0x7FF, XOR ((counter >> 16) + 1) * (file ? file : 2) XOR ((counter & 0xFFFF) + 1) * format. The game takes
   the newest valid copy of each file, so a file is lost only when *both* of its copies are bad. */
static uint32_t crc32_of(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFF;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1)); }
    return ~c;
}
static uint32_t rd32le(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
int rt_save_block_state(const uint8_t *b) {    /* 0 empty / unused, 1 valid, -1 broken */
    if (rd32le(b) != 0x5A42446Du) { for (int i = 0; i < 0x800; i++) if (b[i] != 0xFF && b[i] != 0) return -1; return 0; }
    if (b[0xC] == 0xFF) return 0;
    if (b[0xC] > 1 || b[0xD] != 3) return -1;
    uint32_t ctr = rd32le(b + 4), file = b[0xC], fmt = b[0xD];
    uint32_t want = crc32_of(b + 0x10, 0x7F0) ^ ((((ctr >> 16) + 1) * (file ? file : 2)) ^ (((ctr & 0xFFFF) + 1) * fmt));
    return want == rd32le(b + 8) ? 1 : -1;
}
/* bit n set: save file n is broken (a copy of it exists, none of them is valid) */
int rt_save_broken_files(const uint8_t *img) {
    int have[2] = { 0, 0 }, good[2] = { 0, 0 }, stray = 0;
    for (int k = 0; k < 4; k++) {
        const uint8_t *b = img + k * 0x800; int st = rt_save_block_state(b);
        int f = rd32le(b) == 0x5A42446Du && b[0xC] <= 1 ? b[0xC] : -1;
        if (f >= 0) { have[f] = 1; good[f] |= st == 1; }
        else if (st < 0) stray = 1;                                   /* a block that is neither empty nor a save: count it against both files */
    }
    int bad = 0;
    for (int f = 0; f < 2; f++) if (have[f] && !good[f]) bad |= 1 << f;
    if (stray && !(good[0] || good[1])) bad |= 3;
    return bad;
}
int rt_save_valid_files(const uint8_t *img) {  /* number of save files with a valid copy */
    int good[2] = { 0, 0 };
    for (int k = 0; k < 4; k++) { const uint8_t *b = img + k * 0x800; if (rt_save_block_state(b) == 1) good[b[0xC]] = 1; }
    return good[0] + good[1];
}
const uint8_t *rt_eeprom_image(void) { return eeprom; }
void rt_eeprom_frame(void) { if (ee_idle < 1000000) ee_idle++; }
unsigned rt_eeprom_idle_frames(void) { return ee_idle; }

/* Writes the whole file under a temporary name and then puts it in place, so a crash or a full disk never leaves a cut-off save. */
static int write_atomic(const char *path, const uint8_t *d, size_t n) {
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb"); if (!f) return 0;
    size_t w = fwrite(d, 1, n, f); int ok = w == n && fflush(f) == 0; ok &= fclose(f) == 0;
    if (!ok) { remove(tmp); return 0; }
#ifdef _WIN32
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { remove(tmp); return 0; }
#else
    if (rename(tmp, path)) { remove(tmp); return 0; }
#endif
    return 1;
}
void rt_eeprom_init(const char *save_path) {
    memset(eeprom, 0xFF, sizeof eeprom); ee_path = save_path; ee_loaded = 1; ee_disk_broken = 0;
    if (save_path) { FILE *f = fopen(save_path, "rb"); if (f) { size_t n = fread(eeprom, 1, EE_SIZE, f); (void)n; fclose(f); } }
    ee_disk_broken = rt_save_broken_files(eeprom);
}
/* Saves the EEPROM to disk, but never a picture of it that would lose a saved game: if a save file that is fine on disk has no valid copy in
   the new picture (a cheat or a bug wrote nonsense, or the game is caught half way through a save of both copies), the file on disk is kept,
   the refused picture goes to <save>.refused for a bug report, and rt_save_refused is set (the window says so). The next good picture is
   saved as usual. force: on exit (also a save that is half written is then complete or the old copy stays valid). */
static int flush(int force) {
    if (!ee_path || !ee_dirty) return 1;
    if (!force && ee_idle < 30) return 0;                              /* the game is still writing: wait for the whole save */
    int broken = rt_save_broken_files(eeprom) & ~ee_disk_broken;
    if (broken) {
        char r[1100]; snprintf(r, sizeof r, "%s.refused", ee_path); write_atomic(r, eeprom, EE_SIZE);
        if (!rt_save_refused) fprintf(stderr, "[save] refused to overwrite the save: file %d would be broken (kept the one on disk, picture in %s)\n", broken & 1 ? 1 : 2, r);
        rt_save_refused = 1; ee_dirty = 0; return 0;
    }
    if (!write_atomic(ee_path, eeprom, EE_SIZE)) return 0;
    ee_disk_broken = rt_save_broken_files(eeprom); ee_dirty = 0; return 1;
}
void rt_eeprom_flush(void) { flush(0); }
void rt_eeprom_flush_now(void) { flush(1); }
/* Save export / import. A .sav is the raw 64 KiB; DeSmuME's .dsv (raw + 122 byte footer) is accepted too. Returns 0 on success, else a message. */
const char *rt_eeprom_export(const char *path) {
    rt_eeprom_flush_now(); return write_atomic(path, eeprom, EE_SIZE) ? NULL : "The file could not be written.";
}
const char *rt_eeprom_import(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return "The file cannot be opened.";
    static uint8_t buf[EE_SIZE + 4096]; size_t n = fread(buf, 1, sizeof buf, f); fclose(f);
    if (n != EE_SIZE && !(n > EE_SIZE && n <= EE_SIZE + 512)) return "This is not a save file of this game (a .sav is exactly 64 KiB).";
    int blank = 1; for (size_t i = 0; i < 4096; i++) if (buf[i] != 0xFF && buf[i] != 0) { blank = 0; break; }
    if (blank) return "The file is empty (no save data in it).";
    if (!rt_save_valid_files(buf)) return "This file holds no valid save of this game (its checksums do not match). Your save was not changed.";
    if (ee_path) {                                                   /* keep the current save as .bak */
        char bak[1024]; snprintf(bak, sizeof bak, "%s.bak", ee_path); rt_eeprom_flush_now(); FILE *a = fopen(ee_path, "rb");
        if (a) { static uint8_t cur[EE_SIZE]; size_t m = fread(cur, 1, EE_SIZE, a); fclose(a); if (m == EE_SIZE) write_atomic(bak, cur, m); }
    }
    memcpy(eeprom, buf, EE_SIZE); ee_dirty = 1; ee_disk_broken = 0; return write_atomic(ee_path, eeprom, EE_SIZE) ? (ee_dirty = 0, NULL) : "The save could not be written.";
}
static uint8_t ee_byte(uint8_t in, int last) {
    uint8_t out = 0xFF;
    if (!ee_loaded) rt_eeprom_init(NULL);
    if (ee_step == 0) { ee_cmd = in; ee_step = 1; ee_addr = 0; out = 0xFF;
        if (in == 0x06) ee_wel = 1; else if (in == 0x04) ee_wel = 0; }
    else if (ee_cmd == 0x05) out = (uint8_t)(ee_wel << 1);                       /* RDSR: not busy; 512 Kbit parts report BP bits 0 */
    else if (ee_cmd == 0x03 || ee_cmd == 0x02) {
        if (ee_step <= 2) { ee_addr = (ee_addr << 8) | in; ee_step++; out = 0xFF; }
        else if (ee_cmd == 0x03) { out = eeprom[ee_addr & (EE_SIZE - 1)]; ee_addr++; }
        else if (ee_wel) { static int lg = -1; if (lg < 0) lg = getenv("DBZ_EELOG") != NULL; if (lg && ee_addr % 128 == 0) fprintf(stderr, "[eeprom] write page %04X clock %llu\n", ee_addr, (unsigned long long)machine_clock); uint32_t pg = ee_addr & ~0x7Fu; eeprom[ee_addr & (EE_SIZE - 1)] = in; ee_addr = pg | ((ee_addr + 1) & 0x7F); ee_dirty = 1; ee_idle = 0; }
    }
    if (last) { if (ee_cmd == 0x02) ee_wel = 0; ee_step = 0; }
    return out;
}
uint32_t auxspi_read(int cpu, uint32_t off, int size) {
    (void)cpu; uint32_t v;
    if (off == 0x1A0) v = aux_cnt & 0xE0C3; else if (off == 0x1A2) v = aux_out; else return 0;
    (void)size; return v;
}
void auxspi_write(int cpu, uint32_t off, uint32_t v, int size) {
    (void)cpu; (void)size;
    if (off == 0x1A0) { aux_cnt = (uint16_t)v; if (!(v & 0x8000)) ee_step = 0; }
    else if (off == 0x1A2 && (aux_cnt & 0x8000) && (aux_cnt & 0x2000)) {
        aux_out = ee_byte((uint8_t)v, !(aux_cnt & 0x40));
        if (aux_cnt & 0x4000) irq_raise(card_busy ? card_cpu : card_owner(), 1u << 20);
    }
}

/* snapshots: everything of the machine except the save chip's contents (a snapshot never changes the game's save; see snapshot.h) */
void machine_snap(Snap *s) {
    SNAP(s, ram); SNAP(s, swram); SNAP(s, wram7); SNAP(s, wramcnt); SNAP(s, machine_clock); SNAP(s, exmemcnt);
    SNAP(s, sync_out); SNAP(s, sync_irq_en); SNAP(s, q); SNAP(s, qn); SNAP(s, last_read); SNAP(s, cnt_send_irq); SNAP(s, cnt_recv_irq); SNAP(s, cnt_enable); SNAP(s, cnt_err);
    SNAP(s, t_reload); SNAP(s, t_cnt); SNAP(s, t_ctrl); SNAP(s, t_acc);
    SNAP(s, card_buf); SNAP(s, card_len); SNAP(s, card_pos); SNAP(s, card_ctl_shadow); SNAP(s, card_busy); SNAP(s, card_cpu);
    SNAP(s, aux_cnt); SNAP(s, aux_out); SNAP(s, ee_step); SNAP(s, ee_cmd); SNAP(s, ee_wel); SNAP(s, ee_addr);
    SNAP_OK(s, qn[0] >= 0 && qn[0] <= 16 && qn[1] >= 0 && qn[1] <= 16 && card_len <= sizeof card_buf && card_len % 4 == 0 && card_pos <= card_len && card_pos % 4 == 0 && (card_cpu == 0 || card_cpu == 1));
}

int rt_language = 1;
uint32_t rt_save_language(uint32_t lang) { (void)lang; return (uint32_t)(rt_language >= 1 && rt_language <= 5 ? rt_language : 1); }
