/* Runtime support for lifted ARM9 code. Hand-written, GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stddef.h>

/* The same lifted-code ABI serves both CPUs; ARM7 translation units are built with -DCPU7 and get their own bus/system symbols. */
#ifdef CPU7
#define bus_rd32 a7_rd32
#define bus_rd16 a7_rd16
#define bus_rd8 a7_rd8
#define bus_wr32 a7_wr32
#define bus_wr16 a7_wr16
#define bus_wr8 a7_wr8
#define rt_swi a7_swi
#define rt_mrc a7_mrc
#define rt_mrc15_flags a7_mrc15_flags
#define rt_mcr a7_mcr
#define rt_undefined a7_undefined
#endif

typedef struct Cpu {
    uint32_t r[16];
    uint8_t n, z, cf, vf, q;      /* condition flags */
    uint32_t cpsr_ctl;            /* low byte of CPSR: I/F/T bits + mode (flags live in n/z/cf/vf/q) */
    uint32_t spsr;                /* SPSR of the current mode */
    uint32_t bank_sp[6], bank_lr[6], bank_spsr[6];   /* usr/sys, fiq, irq, svc, abt, und */
    uint32_t fiq_r8_12[5], usr_r8_12[5];
    uint32_t pc_in;               /* entry pc handed to a block (supports jumps into the middle of a block) */
    void *user;
} Cpu;

typedef uint32_t (*ArmBlock)(Cpu *);
typedef struct CodeRegion { uint32_t base, size; const ArmBlock *tab; } CodeRegion;

/* ---- memory bus (implemented by the runtime) ---- */
uint32_t bus_rd32(uint32_t a);
uint32_t bus_rd16(uint32_t a);
uint32_t bus_rd8(uint32_t a);
void bus_wr32(uint32_t a, uint32_t v);
void bus_wr16(uint32_t a, uint32_t v);
void bus_wr8(uint32_t a, uint32_t v);
#define RD32(a) bus_rd32((a) & ~3u)
#define RD16(a) bus_rd16((a) & ~1u)
#define RD8(a)  bus_rd8(a)
#define WR32(a, v) bus_wr32((a) & ~3u, (v))
#define WR16(a, v) bus_wr16((a) & ~1u, (v))
#define WR8(a, v)  bus_wr8((a), (v))

static inline uint32_t rt_rd32_rot(Cpu *c, uint32_t a) {
    (void)c;
    uint32_t v = bus_rd32(a & ~3u);
    unsigned s = (a & 3u) * 8;
    return s ? (v >> s) | (v << (32 - s)) : v;
}

/* ---- ALU helpers ---- */
#define ADD_F(res, a, b, cin) do { \
    uint64_t t_ = (uint64_t)(a) + (uint64_t)(b) + (uint64_t)(cin); \
    (res) = (uint32_t)t_; \
    c->n = (res) >> 31; c->z = (res) == 0; c->cf = (uint8_t)(t_ >> 32); \
    c->vf = (uint8_t)((((a) ^ (res)) & ((b) ^ (res))) >> 31); } while (0)
/* a - b - !cin  ==  a + ~b + cin */
#define SUB_F(res, a, b, cin) do { \
    uint32_t nb_ = ~(b); \
    uint64_t t_ = (uint64_t)(a) + (uint64_t)nb_ + (uint64_t)(cin); \
    (res) = (uint32_t)t_; \
    c->n = (res) >> 31; c->z = (res) == 0; c->cf = (uint8_t)(t_ >> 32); \
    c->vf = (uint8_t)((((a) ^ (res)) & (nb_ ^ (res))) >> 31); } while (0)

static inline uint32_t rt_shv(int ty, uint32_t v, uint32_t n, uint32_t cf) {
    (void)cf;
    switch (ty) {
    case 0: return n == 0 ? v : n < 32 ? v << n : 0;
    case 1: return n == 0 ? v : n < 32 ? v >> n : 0;
    case 2: return n == 0 ? v : n < 32 ? (uint32_t)((int32_t)v >> n) : (uint32_t)((int32_t)v >> 31);
    default: n &= 31; return n == 0 ? v : (v >> n) | (v << (32 - n));
    }
}
static inline uint32_t rt_shc(int ty, uint32_t v, uint32_t n, uint32_t cf) {
    if (n == 0) return cf;
    switch (ty) {
    case 0: return n < 32 ? (v >> (32 - n)) & 1 : n == 32 ? v & 1 : 0;
    case 1: return n < 32 ? (v >> (n - 1)) & 1 : n == 32 ? v >> 31 : 0;
    case 2: return n < 32 ? (v >> (n - 1)) & 1 : v >> 31;
    default: n &= 31; return n == 0 ? v >> 31 : (v >> (n - 1)) & 1;
    }
}

static inline uint32_t rt_clz(uint32_t v) {
    if (!v) return 32;
    uint32_t n = 0;
    while (!(v & 0x80000000u)) { v <<= 1; n++; }
    return n;
}

/* saturating arithmetic (QADD etc.), Q flag is sticky */
static inline uint32_t rt_sat_add(Cpu *c, int32_t a, int32_t b) {
    int64_t r = (int64_t)a + b;
    if (r > INT32_MAX) { c->q = 1; return 0x7FFFFFFFu; }
    if (r < INT32_MIN) { c->q = 1; return 0x80000000u; }
    return (uint32_t)r;
}
static inline uint32_t rt_qadd(Cpu *c, uint32_t m, uint32_t n) { return rt_sat_add(c, (int32_t)m, (int32_t)n); }
static inline uint32_t rt_qsub(Cpu *c, uint32_t m, uint32_t n) {
    int64_t r = (int64_t)(int32_t)m - (int32_t)n;
    if (r > INT32_MAX) { c->q = 1; return 0x7FFFFFFFu; }
    if (r < INT32_MIN) { c->q = 1; return 0x80000000u; }
    return (uint32_t)r;
}
static inline uint32_t rt_qdadd(Cpu *c, uint32_t m, uint32_t n) { return rt_qadd(c, m, rt_sat_add(c, (int32_t)n, (int32_t)n)); }
static inline uint32_t rt_qdsub(Cpu *c, uint32_t m, uint32_t n) { return rt_qsub(c, m, rt_sat_add(c, (int32_t)n, (int32_t)n)); }
/* 32-bit add that sets Q on signed overflow (SMLAxy / SMLAWy) */
static inline uint32_t rt_add_q(Cpu *c, uint32_t a, uint32_t b) {
    uint32_t r = a + b;
    if ((~(a ^ b) & (a ^ r)) >> 31) c->q = 1;
    return r;
}

/* ---- system state (implemented by the runtime) ---- */
uint32_t rt_cpsr_get(Cpu *c);
void rt_cpsr_set(Cpu *c, uint32_t v, uint32_t mask);
uint32_t rt_spsr_get(Cpu *c);
void rt_spsr_set(Cpu *c, uint32_t v, uint32_t mask);
void rt_cpsr_from_spsr(Cpu *c);
uint32_t *rt_user_reg(Cpu *c, int r);   /* user-mode register view for LDM/STM with the S bit */
uint32_t rt_mrc(Cpu *c, int cp, int op1, int crn, int crm, int op2);
void rt_mrc15_flags(Cpu *c, int cp, int op1, int crn, int crm, int op2);
void rt_mcr(Cpu *c, int cp, int op1, int crn, int crm, int op2, uint32_t v);
void rt_swi(Cpu *c, uint32_t num);
void rt_undefined(Cpu *c, uint32_t addr, uint32_t word);
extern uint8_t cheat_shift[3];            /* see machine.c */
uint32_t rt_cheat_add(uint32_t a, uint32_t b, unsigned shift);   /* experience / AP multiplier: a + (b << shift), never past 0x7FFFFFFF (no wrap to a small or negative total) */
uint32_t rt_msg_delay(uint32_t frames);       /* "Faster messages" cheat: the frames the message parser waits after a letter */
uint32_t rt_save_language(uint32_t lang);     /* loading a save: the language the game switches to (the setting, not the one stored in the save) */
void rt_glyph_done(Cpu *c);                /* ... and at its end */
void rt_blit_hook(Cpu *c);                 /* ... and at the entry of its canvas blit (a cached letter copied into a canvas) */
void rt_glyph_hook(Cpu *c);                /* HD text: called at the entry of the game's glyph routine (text.c) */
