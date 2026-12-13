/* Dual-CPU machine model: shared state, scheduler, per-CPU dispatcher. GPL-3.0-or-later. */
#pragma once
#include "arm_rt.h"
#include <stdio.h>

typedef struct CpuCtx CpuCtx;
struct CpuCtx {
    Cpu cpu;
    uint32_t pc;                          /* next pc (bit0 = Thumb) */
    const CodeRegion *regions; int nregions;
    int halted; uint32_t wait_mask;       /* BIOS Halt / IntrWait state */
    uint32_t irq_vec_addr;                /* address of the game's IRQ handler pointer */
    uint32_t bios_flag_addr;              /* BIOS "IRQ check flags" word used by IntrWait */
    int is7;
    uint8_t *io;                          /* IO register backing store (ME/IE/IF live at 0x208/0x210/0x214) */
    uint32_t (*rd32)(uint32_t); void (*wr32)(uint32_t, uint32_t);
    uint32_t (*thumb)(Cpu *, uint32_t);   /* optional interpreter for the few Thumb functions */
    uint64_t blocks;
    uint32_t irq_count[32];
    uint32_t break_pc;                    /* debugging: stop with a register/trace dump when this pc is reached */
    uint32_t stall;                       /* blocks of simulated time consumed by BIOS delay loops */
    uint32_t trace[1024]; unsigned trace_i;
    const char *name;
};

/* ---- cpu.c ---- */
void cpu_init(CpuCtx *x, const char *name, int is7, const CodeRegion *regions, int n, uint32_t entry);
void cpu_run_slice(CpuCtx *x, unsigned nblocks);
void cpu_fatal(CpuCtx *x, uint32_t pc, const char *why);
int cpu_irq_line(CpuCtx *x);
extern CpuCtx *cpu_ctx[2];               /* [0] = ARM9, [1] = ARM7 */

/* ---- machine.c ---- */
extern uint8_t ram[0x400000];            /* main RAM (shared) */
extern uint8_t swram[0x8000];            /* shared WRAM */
extern uint8_t wram7[0x10000];           /* ARM7 WRAM */
extern uint8_t cheat_shift[3];           /* experience / AP multiplier cheats as left shifts (0 = off), read by hooks in the lifted ARM9 code */
extern uint8_t wramcnt;                  /* WRAMCNT (0x04000247) */
extern uint64_t machine_clock;           /* advances one "scanline" (40) per slice */
uint32_t rt_line(void);
void irq_raise(int cpu, uint32_t bit);
uint32_t ipc_sync_read(int cpu);
void ipc_sync_write(int cpu, uint32_t v);
uint32_t ipc_fifocnt_read(int cpu);
void ipc_fifocnt_write(int cpu, uint32_t v);
void ipc_fifo_send(int cpu, uint32_t v);
uint32_t ipc_fifo_recv(int cpu);
uint32_t auxspi_read(int cpu, uint32_t off, int size);
void auxspi_write(int cpu, uint32_t off, uint32_t v, int size);
void rt_eeprom_init(const char *save_path);
void rt_eeprom_flush(void);              /* saves to disk once the game has finished writing; never replaces a good save file with a broken one */
void rt_eeprom_flush_now(void);          /* the same, also while the game is writing (on exit) */
void rt_eeprom_frame(void);              /* once per frame (counts the frames since the game last wrote its save) */
unsigned rt_eeprom_idle_frames(void);
const uint8_t *rt_eeprom_image(void);    /* the 64 KiB EEPROM */
int rt_save_block_state(const uint8_t *block);   /* one 0x800 block of the game's save: 0 empty, 1 valid, -1 broken */
int rt_save_broken_files(const uint8_t *img);    /* bit n: save file n has copies but none of them is valid */
int rt_save_valid_files(const uint8_t *img);     /* save files with a valid copy (0..2) */
extern int rt_save_refused;              /* set when a flush was refused to protect the save */
const char *rt_eeprom_export(const char *path);   /* NULL on success, otherwise an error text */
const char *rt_eeprom_import(const char *path);   /* replaces the save (the old one becomes .bak); the game must be restarted afterwards */
void machine_tick(void);                 /* once per scanline: VBlank/HBlank/VCount IRQs, timers */
void dma_write_hook(int cpu, uint32_t off, int size);   /* call after a DMA register write */
void dma_card_trigger(int cpu, uint32_t words);
extern uint16_t exmemcnt;                /* EXMEMCNT: bit 11 gives the game card to the ARM7 */
uint32_t card_ctrl_read(int cpu);
void card_ctrl_write(int cpu, uint32_t v);
uint32_t card_pop_word(int cpu);
typedef struct BusFns { uint32_t (*rd32)(uint32_t); uint32_t (*rd16)(uint32_t); void (*wr32)(uint32_t, uint32_t); void (*wr16)(uint32_t, uint32_t); } BusFns;
void machine_set_bus(int cpu, const BusFns *b);
void timers_tick(int cpu, uint32_t cycles);
void timers_write(int cpu, uint32_t off, uint32_t v, int size);
uint32_t timers_read(int cpu, uint32_t off);

/* ---- audio.c ---- */
void audio_tick(void);
int audio_drain(int16_t *dst, int max_frames);
void audio_key(int n, int on);                                 /* a sound channel was switched off / on (audio.c) */

/* ---- gx.c (3D engine) ---- */
void gx_reset(void);
void gx_write_fifo(uint32_t v);
void gx_write_port(uint32_t off, uint32_t v);
void gx_write_stat(uint32_t v);
uint32_t gx_read(uint32_t off);
void gx_vblank(void);
void gx_render_line(void);
int gx_irq_mode(void);
void rt_par_run(void (*fn)(int, void *), void *arg, int n);   /* gx.c: runs fn(0..n-1) on a small thread pool, returns when all are done */
extern int gx_scale, gx_smooth;           /* Enhanced mode: 3D at gx_scale x the DS resolution (1, 2, 4, 8), filtered textures */
extern uint32_t *gx_hi;                  /* the hi-res 3D frame when gx_scale > 1 */
extern uint32_t *rt_hires_buf[2]; extern int rt_hires_scale, rt_hires_has[2];   /* after rt_render_screens: the screens that have a hi-res picture (3D layer / HD text): size 256 * scale x 192 * scale */
extern uint32_t gx_frame[256 * 192];       /* last rendered 3D frame, 0xAARRGGBB (A = 0: transparent) */
extern int gx_frames;
extern unsigned long long key_reads7, key_reads9;
extern int prof_on; extern uint32_t prof9[0x100000];

/* ---- arm9.c / arm7.c ---- */
void arm9_init(void); void arm7_init(void);
extern CpuCtx arm9_ctx, arm7_ctx;
uint8_t *rt_ram(void);
uint32_t a9_rd32(uint32_t a); uint32_t a9_rd16(uint32_t a); uint32_t a9_rd8(uint32_t a);
/* ---- text.c (HD text) ---- */
extern int rt_hd_text;
extern int rt_language;                   /* firmware language the game reads at boot (1 English, 2 French, 3 German, 4 Italian, 5 Spanish); set before arm7_init */
void rt_text_note_dma(uint32_t src, uint32_t dst, uint32_t len);
int rt_text_vram_pixel(uint32_t vram_addr, int nib, uint32_t *ni);
int rt_text_tagged(int canvas, uint32_t ni, int shown);
int rt_text_under(int canvas, uint32_t ni);        /* the canvas pixel before the letter was drawn there (0 = transparent) */
void rt_text_begin_frame(void);
int rt_text_label_texture(const char *txt, float slant, int w, int h, int S, const uint16_t *col, const uint8_t *alpha, uint32_t *out);   /* a word texture at S times its size (text.c) */
void rt_text_set_datadir(const char *dir); const char *rt_text_font_path(void);
int rt_ui_text_width(float px, const char *utf8);    /* the window's panels: the system font (none: 0 / nothing drawn) */
int rt_ui_text(uint32_t *argb, int w, int h, int x, int y, float px, uint32_t rgb, const char *utf8);
void rt_text_draw(int canvas, uint32_t *hr, int S, const uint32_t *with_text, const uint32_t *without_text, int hofs, int vofs);   /* ARM9 bus reads (text.c) */
void rt_dump_state(void);
void rt_render_screens(uint32_t *top, uint32_t *bottom);
extern uint16_t host_keys, host_ext;       /* front end input: KEYINPUT bits 0-9 (1 = pressed), EXTKEYIN bits 0-1 = X/Y */
extern int touch_down, touch_x, touch_y;
void rt_card_set_rom(FILE *f);
void rt_load_firmware(const char *path);
