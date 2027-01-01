/* Nintendo DS 3D engine: GXFIFO command processor (matrix stacks, vertex transform, lighting), polygon clipper and a perspective-correct
   software rasterizer with textures. Commands run immediately (the FIFO is always "empty"); the frame is rendered on SWAP_BUFFERS. GPL-3.0-or-later. */
#include "machine.h"
#include "snapshot.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void rt_video_state(const uint8_t **io, const uint8_t **p, const uint8_t **v, const uint8_t **o);
const uint8_t *rt_vram_banks(void);

/* ---------------------------------------------------------------- state ---- */
typedef struct { double m[16]; } Mat;               /* OpenGL layout: m[col*4 + row] */
typedef struct { double x, y, z, w, r, g, b, s, t; } Vtx;
typedef struct {
    int n; Vtx v[4];
    uint32_t attr, texparam, pltt;
    int texon;
} Poly;

static Mat mproj, mpos, mvec, mtex, spos[32], svec[32], sproj_s, stex_s;
static int mode_, sp_pos;
static Mat clipm; static int clip_dirty = 1;
static uint32_t cmd_pending[4]; static int cmd_n, cmd_i;   /* packed GXFIFO command word being executed */
static uint32_t params[32]; static int nparams;
static int cur_cmd;
static double vx, vy, vz;                                  /* last vertex (for XY/XZ/YZ/DIFF) */
static double cr = 1, cg = 1, cb = 1, tex_s, tex_t;
static uint32_t cur_attr, cur_texparam, cur_pltt;
static int begin_type = -1, vcount; static Vtx strip[4], qs[4], tstrip[3]; static int qs_n;   /* the vertices of the strip being built */
static uint32_t dif_amb, spe_emi; static double light_dir[4][3]; static uint32_t light_col[4];
static uint32_t vp_x1, vp_y1, vp_x2 = 255, vp_y2 = 191;
static int swap_pending;
static uint32_t gxstat_irq, gxstat_err;
#define MAXPOLY 4096
static Poly poly_a[MAXPOLY], poly_b[MAXPOLY];
static Poly *polys = poly_a; static int npoly;               /* the list the game is filling */
static Poly *rpolys = poly_b; static int rnpoly;             /* the list latched by SWAP_BUFFERS at VBlank: drawn at line 215, as the hardware does */
static uint32_t rvp_x1, rvp_y1, rvp_x2 = 255, rvp_y2 = 191; static int raster_pending;   /* the viewport that goes with the latched list */
uint32_t gx_frame[256 * 192];                              /* last completed frame: 0xAARRGGBB, A = 0 where nothing was drawn, FF opaque, else the 5 bit alpha * 8 */
int gx_scale = 1, gx_smooth = 0;                              /* Enhanced mode: render the 3D at gx_scale times the DS resolution, filtered textures (gx_smooth) only in the test harness for now */
uint32_t *gx_hi;                                               /* the hi-res frame (0xAARRGGBB) when gx_scale > 1; gx_frame is then its 256x192 sample for the 2D compositor */
static float *zbuf; static int buf_scale;
static uint32_t *fbuf;                                         /* what the rasterizer writes: gx_frame at 1x, gx_hi otherwise */
static int RW = 256, RH = 192, cur_scale = 1;                  /* size / scale of the pass being rasterized (the 1x pass always feeds the 2D compositor) */
static void ensure_buffers(void) {
    int S = gx_scale < 1 ? 1 : gx_scale > 8 ? 8 : gx_scale;
    if (S != buf_scale || !zbuf) { free(zbuf); free(gx_hi); gx_hi = NULL; zbuf = malloc(sizeof(float) * (size_t)256 * S * 192 * S); if (S > 1) gx_hi = malloc(4 * (size_t)256 * S * 192 * S); buf_scale = S; }
    gx_scale = S;
}
static void set_pass(int S) { cur_scale = S; RW = 256 * S; RH = 192 * S; fbuf = S > 1 ? gx_hi : gx_frame; }
int gx_frames;

static const uint8_t *g_io, *g_pal, *g_vram, *g_oam;

static void ident(Mat *a) { memset(a, 0, sizeof *a); a->m[0] = a->m[5] = a->m[10] = a->m[15] = 1; }
static Mat mul(const Mat *a, const Mat *b) {            /* a * b (column-vector convention) */
    Mat r;
    for (int c = 0; c < 4; c++) for (int rw = 0; rw < 4; rw++) { double s = 0; for (int k = 0; k < 4; k++) s += a->m[k * 4 + rw] * b->m[c * 4 + k]; r.m[c * 4 + rw] = s; }
    return r;
}
static double fx(uint32_t v) { return (int32_t)v / 4096.0; }

void gx_reset(void) {
    ident(&mproj); ident(&mpos); ident(&mvec); ident(&mtex);
    for (int i = 0; i < 32; i++) { ident(&spos[i]); ident(&svec[i]); }
    ident(&sproj_s); ident(&stex_s);
    cur_texparam = 0; rt_video_state(&g_io, &g_pal, &g_vram, &g_oam); g_vram = rt_vram_banks();
}

static Mat *cur_mat(void) { return mode_ == 0 ? &mproj : mode_ == 3 ? &mtex : &mpos; }
static void apply(const Mat *a) {                        /* current = current * a */
    Mat *c = cur_mat(); *c = mul(c, a); if (mode_ == 2) mvec = mul(&mvec, a);
    clip_dirty = 1;
}
static void load(const Mat *a) { *cur_mat() = *a; if (mode_ == 2) mvec = *a; clip_dirty = 1; }

/* ---------------------------------------------------------------- vertices ---- */
static void light_vertex(double nx, double ny, double nz) {
    double dr = (dif_amb & 31) / 31.0, dg = ((dif_amb >> 5) & 31) / 31.0, db = ((dif_amb >> 10) & 31) / 31.0;
    double ar = ((dif_amb >> 16) & 31) / 31.0, ag = ((dif_amb >> 21) & 31) / 31.0, ab = ((dif_amb >> 26) & 31) / 31.0;
    double er = ((spe_emi >> 16) & 31) / 31.0, eg = ((spe_emi >> 21) & 31) / 31.0, eb = ((spe_emi >> 26) & 31) / 31.0;
    double tx = mvec.m[0] * nx + mvec.m[4] * ny + mvec.m[8] * nz, ty = mvec.m[1] * nx + mvec.m[5] * ny + mvec.m[9] * nz, tz = mvec.m[2] * nx + mvec.m[6] * ny + mvec.m[10] * nz;
    double r = er, g = eg, b = eb;
    for (int i = 0; i < 4; i++) {
        if (!((cur_attr >> i) & 1)) continue;
        double lr = (light_col[i] & 31) / 31.0, lg = ((light_col[i] >> 5) & 31) / 31.0, lb = ((light_col[i] >> 10) & 31) / 31.0;
        double d = -(light_dir[i][0] * tx + light_dir[i][1] * ty + light_dir[i][2] * tz); if (d < 0) d = 0; if (d > 1) d = 1;
        r += lr * (dr * d + ar); g += lg * (dg * d + ag); b += lb * (db * d + ab);
    }
    cr = r > 1 ? 1 : r; cg = g > 1 ? 1 : g; cb = b > 1 ? 1 : b;
}

static void emit_poly(const Vtx *v, int n) {
    if (npoly >= MAXPOLY) return;
    Poly *p = &polys[npoly++]; p->n = n; memcpy(p->v, v, n * sizeof(Vtx));
    p->attr = cur_attr; p->texparam = cur_texparam; p->pltt = cur_pltt; p->texon = 1;
}

static void add_vertex(void) {
    if (clip_dirty) { clipm = mul(&mproj, &mpos); clip_dirty = 0; }
    Vtx v; const double *m = clipm.m;
    v.x = m[0] * vx + m[4] * vy + m[8] * vz + m[12]; v.y = m[1] * vx + m[5] * vy + m[9] * vz + m[13];
    v.z = m[2] * vx + m[6] * vy + m[10] * vz + m[14]; v.w = m[3] * vx + m[7] * vy + m[11] * vz + m[15];
    v.r = cr; v.g = cg; v.b = cb;
    double s = tex_s, t = tex_t; int gen = cur_texparam >> 30;
    if (gen == 1) { const double *T = mtex.m; double s2 = s * T[0] + t * T[4] + T[8] * 16 + T[12] * 16, t2 = s * T[1] + t * T[5] + T[9] * 16 + T[13] * 16; s = s2; t = t2; }
    v.s = s / 16.0; v.t = t / 16.0;                      /* texel units */
    if (begin_type < 0) return;
    vcount++;
    switch (begin_type) {
    case 0: strip[(vcount - 1) % 3] = v; if (vcount % 3 == 0) emit_poly(strip, 3); break;
    case 1: strip[(vcount - 1) % 4] = v; if (vcount % 4 == 0) emit_poly(strip, 4); break;
    case 2: {
        Vtx *h = tstrip; h[(vcount - 1) % 3] = v; if (vcount < 3) break;
        int k = vcount - 3; Vtx a = h[k % 3], b = h[(k + 1) % 3], c = h[(k + 2) % 3], t3[3];
        if (k & 1) { t3[0] = b; t3[1] = a; } else { t3[0] = a; t3[1] = b; } t3[2] = c; emit_poly(t3, 3); break; }
    case 3:                                              /* quad strip: window of 4, emitted as (0,1,3,2), then slides by two */
        qs[qs_n++] = v;
        if (qs_n == 4) { Vtx o[4] = { qs[0], qs[1], qs[3], qs[2] }; emit_poly(o, 4); qs[0] = qs[2]; qs[1] = qs[3]; qs_n = 2; }
        break;
    }
}

/* ---------------------------------------------------------------- textures ---- */
static const uint8_t *tex_ptr(uint32_t a) {
    uint32_t slot = (a >> 17) & 3;
    for (int b = 0; b < 4; b++) { uint8_t c = g_io[0x240 + b]; if ((c & 0x87) == 0x83 && (uint32_t)((c >> 3) & 3) == slot) return g_vram + b * 0x20000 + (a & 0x1FFFF); }
    return NULL;
}
static const uint8_t *pal_ptr(uint32_t a) {
    uint32_t slot = a >> 14;
    uint8_t e = g_io[0x244], f = g_io[0x245], g = g_io[0x246];
    if ((e & 0x87) == 0x83 && slot < 4) return g_vram + 0x80000 + a;
    if ((f & 0x87) == 0x83) { uint32_t s = ((f >> 3) & 1) + ((f >> 3) & 2) * 2; if (slot == s) return g_vram + 0x90000 + (a & 0x3FFF); }
    if ((g & 0x87) == 0x83) { uint32_t s = ((g >> 3) & 1) + ((g >> 3) & 2) * 2; if (slot == s) return g_vram + 0x94000 + (a & 0x3FFF); }
    return NULL;
}
static uint16_t pal16(uint32_t a) { const uint8_t *p = pal_ptr(a); return p ? (uint16_t)(p[0] | (p[1] << 8)) : 0; }

/* returns texel as 5-5-5 colour in *c (r bits 0-4) and alpha 0..31 */
static int texel(const Poly *p, int u, int v, uint16_t *c) {
    uint32_t tp = p->texparam; int fmt = (tp >> 26) & 7, sw = 8 << ((tp >> 20) & 7), th = 8 << ((tp >> 23) & 7);
    if (u < 0 || v < 0 || u >= sw || v >= th) return 0;
    uint32_t base = (tp & 0xFFFF) * 8, idx = (uint32_t)(v * sw + u); const uint8_t *t;
    switch (fmt) {
    case 1: { if (!(t = tex_ptr(base + idx))) return 0; int i = *t & 31, a = *t >> 5; *c = pal16(p->pltt * 16 + i * 2); return (a * 4 + a / 2); }
    case 2: { if (!(t = tex_ptr(base + idx / 4))) return 0; int i = (*t >> ((idx & 3) * 2)) & 3; *c = pal16(p->pltt * 8 + i * 2); return (i == 0 && (tp >> 29 & 1)) ? 0 : 31; }
    case 3: { if (!(t = tex_ptr(base + idx / 2))) return 0; int i = (idx & 1) ? *t >> 4 : *t & 15; *c = pal16(p->pltt * 16 + i * 2); return (i == 0 && (tp >> 29 & 1)) ? 0 : 31; }
    case 4: { if (!(t = tex_ptr(base + idx))) return 0; int i = *t; *c = pal16(p->pltt * 16 + i * 2); return (i == 0 && (tp >> 29 & 1)) ? 0 : 31; }
    case 5: {
        uint32_t blk = (uint32_t)((v / 4) * (sw / 4) + u / 4);
        if (!(t = tex_ptr(base + blk * 4 + (v & 3)))) return 0;
        int i = (*t >> ((u & 3) * 2)) & 3;
        uint32_t ia = 0x20000 + ((base & 0x1FFFF) >> 1) + blk * 2; const uint8_t *ip = tex_ptr(ia); if (!ip) return 0;
        uint16_t info = (uint16_t)(ip[0] | (ip[1] << 8)); uint32_t pb = p->pltt * 16 + (info & 0x3FFF) * 4; int md = info >> 14;
        uint16_t c0 = pal16(pb), c1 = pal16(pb + 2), c2 = pal16(pb + 4), c3 = pal16(pb + 6), r;
        #define MIX(a, b, wa, wb, sh) (uint16_t)(((((a) & 31) * (wa) + ((b) & 31) * (wb)) >> (sh)) | (((((a) >> 5 & 31) * (wa) + ((b) >> 5 & 31) * (wb)) >> (sh)) << 5) | (((((a) >> 10 & 31) * (wa) + ((b) >> 10 & 31) * (wb)) >> (sh)) << 10))
        switch (i) {
        case 0: r = c0; break; case 1: r = c1; break;
        case 2: r = md == 0 ? c2 : md == 1 ? MIX(c0, c1, 1, 1, 1) : md == 2 ? c2 : MIX(c0, c1, 5, 3, 3); break;
        default: if (md < 2) { *c = 0; return 0; } r = md == 2 ? c3 : MIX(c0, c1, 3, 5, 3); break;
        }
        *c = r; return 31; }
    case 6: { if (!(t = tex_ptr(base + idx))) return 0; int i = *t & 7, a = *t >> 3; *c = pal16(p->pltt * 16 + i * 2); return a; }
    case 7: { if (!(t = tex_ptr(base + idx * 2))) return 0; uint16_t d = (uint16_t)(t[0] | (t[1] << 8)); *c = d & 0x7FFF; return (d >> 15) ? 31 : 0; }
    }
    return 0;
}

/* ---- a small thread pool (also used by render.c): rt_par_run(fn, arg, n) runs fn(0..n-1) on worker threads (the caller takes part) and returns when all
   are done. It waits for the jobs, not for the threads: a worker that wakes up late finds nothing left and holds nobody up. ---- */
#ifdef _WIN32
#include <windows.h>
typedef HANDLE Sem;
static void sem_make(Sem *s) { *s = CreateSemaphoreW(NULL, 0, 1024, NULL); }
static void sem_up(Sem *s, int n) { ReleaseSemaphore(*s, n, NULL); }
static void sem_down(Sem *s) { WaitForSingleObject(*s, INFINITE); }
static int cpu_count(void) { SYSTEM_INFO si; GetSystemInfo(&si); return (int)si.dwNumberOfProcessors; }
#else
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
typedef sem_t Sem;
static void sem_make(Sem *s) { sem_init(s, 0, 0); }
static void sem_up(Sem *s, int n) { while (n-- > 0) sem_post(s); }
static void sem_down(Sem *s) { while (sem_wait(s)) {} }
static int cpu_count(void) { return (int)sysconf(_SC_NPROCESSORS_ONLN); }
#endif
static struct { void (*fn)(int, void *); void *arg; int n; } pj; static int pj_left, pj_done, pj_nthreads = -1; static Sem pj_go, pj_fin;
/* Takes one job and does it: -1 = none left, 1 = it was the last one to end. What a job needs is read after it was taken: the next rt_par_run
   cannot begin before every job taken has ended. */
static int par_one(void) {
    int l = __atomic_load_n(&pj_left, __ATOMIC_ACQUIRE);
    do { if (l <= 0) return -1; } while (!__atomic_compare_exchange_n(&pj_left, &l, l - 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    int n = pj.n; pj.fn(n - l, pj.arg);
    return __atomic_add_fetch(&pj_done, 1, __ATOMIC_ACQ_REL) == n;
}
static void par_loop(void) { for (;;) { sem_down(&pj_go); for (int r; (r = par_one()) >= 0; ) if (r) sem_up(&pj_fin, 1); } }
#ifdef _WIN32
static DWORD WINAPI par_worker(LPVOID u) { (void)u; par_loop(); return 0; }
static int par_start(void) { HANDLE h = CreateThread(NULL, 0, par_worker, NULL, 0, NULL); if (h) CloseHandle(h); return h != NULL; }
#else
static void *par_worker(void *u) { (void)u; par_loop(); return NULL; }
static int par_start(void) { pthread_t t; if (pthread_create(&t, NULL, par_worker, NULL)) return 0; pthread_detach(t); return 1; }
#endif
void rt_par_run(void (*fn)(int, void *), void *arg, int n) {
    if (n <= 0) return;
    if (pj_nthreads < 0) {
        int want = cpu_count() - 1; if (want > 15) want = 15; if (want < 1) want = 1;
        sem_make(&pj_go); sem_make(&pj_fin); pj_nthreads = 0; while (pj_nthreads < want && par_start()) pj_nthreads++;
    }
    pj.fn = fn; pj.arg = arg; pj.n = n; pj_done = 0; __atomic_store_n(&pj_left, n, __ATOMIC_RELEASE);
    int wake = n - 1 < pj_nthreads ? n - 1 : pj_nthreads; if (wake > 0) sem_up(&pj_go, wake);
    int last = 0; for (int r; (r = par_one()) >= 0; ) last |= r;
    if (last) return;
    for (int i = 0; i < 4000 && __atomic_load_n(&pj_done, __ATOMIC_ACQUIRE) != n; i++) {      /* the others are nearly done: sleeping would take longer */
#if defined(__x86_64__) || defined(__i386__)
        __builtin_ia32_pause();
#endif
    }
    sem_down(&pj_fin);
}

/* Decoded texels, cached per frame: the same texture is sampled many times per frame, and at hi-res thousands of times per texel. */
typedef struct { uint32_t tp, pltt, gen, frame; int w, h; size_t cap; uint32_t *val, *stamp; int used; } TexCache;      /* frame: last frame that handed this entry out */
static TexCache tcache[256]; static int tcache_next; static uint32_t tc_gen = 1;
static TexCache *tcache_get(const Poly *p) {
    uint32_t key = p->texparam & ~0x30000u;                        /* the repeat / flip bits do not change the texels */
    for (int i = 0; i < 256; i++) if (tcache[i].used && tcache[i].tp == key && tcache[i].pltt == p->pltt) { tcache[i].frame = tc_gen; return &tcache[i]; }
    TexCache *e = NULL;                                            /* a free slot, or one that no triangle of this frame points to */
    for (int k = 0; k < 256 && !e; k++) { TexCache *c = &tcache[(tcache_next + k) % 256]; if (!c->used || c->frame != tc_gen) { e = c; tcache_next = (tcache_next + k + 1) % 256; } }
    if (!e) return NULL;                                           /* all 256 in use this frame: the caller falls back to decoding the texel every time */
    int w = 8 << ((p->texparam >> 20) & 7), h = 8 << ((p->texparam >> 23) & 7); size_t need = (size_t)w * h;
    if (!e->used || e->cap < need) {
        uint32_t *nv = malloc(4 * need), *ns = malloc(4 * need);
        if (!nv || !ns) { free(nv); free(ns); return NULL; }
        free(e->val); free(e->stamp); e->val = nv; e->stamp = ns; e->cap = need;
    }
    e->used = 1; e->frame = tc_gen; e->tp = key; e->pltt = p->pltt; e->w = w; e->h = h; memset(e->stamp, 0, 4 * need);
    return e;
}
static inline int texel_c(TexCache *e, const Poly *p, int u, int v, uint16_t *c) {      /* texel(), remembered for this frame */
    if (!e || u < 0 || v < 0 || u >= e->w || v >= e->h) return texel(p, u, v, c);                  /* no cache entry (cache full) or out of range: decode directly */
    size_t i = (size_t)v * e->w + u;
    if (__atomic_load_n(&e->stamp[i], __ATOMIC_ACQUIRE) != tc_gen) { uint16_t cc = 0; int a = texel(p, u, v, &cc); uint32_t val = (uint32_t)a << 16 | cc; e->val[i] = val; __atomic_store_n(&e->stamp[i], tc_gen, __ATOMIC_RELEASE); *c = cc; return a; }   /* several threads may decode the same texel: same value */
    uint32_t val = e->val[i]; *c = (uint16_t)(val & 0xFFFF); return (int)(val >> 16);
}

/* ---- HD text for words that are 3D textures (the "Victory!!" banner): a known texture (FNV-1a of its raw bytes) is replaced in the hi-res pass by the
   word drawn from the bold font at the pass's scale (built once, see rt_text_label_texture) ---- */
static const struct { uint32_t hash; uint8_t fmt; uint16_t w, h; const char *text; float slant; } tex_words[] = {
    { 0x6F583963, 1, 128, 32, "Victory!!", 0.22f },  /* the banner after a won fight (EU build) */
};
static struct { uint32_t hash; int S; uint32_t *px; } hitex[8]; static int nhitex;
static uint32_t tex_hash(const Poly *p, int w, int h, int fmt) {
    static const int bits[8] = { 0, 8, 2, 4, 8, 2, 8, 16 }; uint32_t n = (uint32_t)w * h * bits[fmt] / 8, base = (p->texparam & 0xFFFF) * 8, hs = 0x811C9DC5u;
    for (uint32_t i = 0; i < n; i++) { const uint8_t *t = tex_ptr(base + i); hs = (hs ^ (t ? *t : 0)) * 0x01000193u; }
    return hs;
}
static const uint32_t *hires_word(const Poly *p, int S) {          /* the hi-res replacement of this texture, or NULL */
    if (!rt_hd_text || S < 2) return NULL;
    int fmt = (p->texparam >> 26) & 7, w = 8 << ((p->texparam >> 20) & 7), h = 8 << ((p->texparam >> 23) & 7), k;
    for (k = 0; k < (int)(sizeof tex_words / sizeof tex_words[0]); k++) if (tex_words[k].fmt == fmt && tex_words[k].w == w && tex_words[k].h == h) break;
    static int log = -1; if (log < 0) log = getenv("DBZ_TEXHASH") != NULL;
    if (k == (int)(sizeof tex_words / sizeof tex_words[0]) && !log) return NULL;
    uint32_t hs = tex_hash(p, w, h, fmt);
    if (log) { static uint32_t seen[8192]; static int ns; int j; for (j = 0; j < ns && seen[j] != (hs ^ p->texparam); j++) {} if (j == ns && ns < 8192) { seen[ns++] = hs ^ p->texparam; fprintf(stderr, "[texhash] tex %08X pltt %X fmt %d %dx%d hash %08X\n", p->texparam, p->pltt, fmt, w, h, hs); } }
    for (k = 0; k < (int)(sizeof tex_words / sizeof tex_words[0]); k++) if (tex_words[k].hash == hs && tex_words[k].fmt == fmt && tex_words[k].w == w && tex_words[k].h == h) break;
    if (k == (int)(sizeof tex_words / sizeof tex_words[0])) return NULL;
    for (int i = 0; i < nhitex; i++) if (hitex[i].hash == hs && hitex[i].S == S) return hitex[i].px;
    uint16_t *col = malloc(sizeof(uint16_t) * w * h); uint8_t *al = malloc((size_t)w * h); uint32_t *px = malloc(4 * (size_t)w * h * S * S);
    if (!col || !al || !px) { free(col); free(al); free(px); return NULL; }
    for (int v = 0; v < h; v++) for (int u = 0; u < w; u++) { uint16_t c = 0; int a = texel(p, u, v, &c); col[v * w + u] = c; al[v * w + u] = (uint8_t)a; }
    int ok = rt_text_label_texture(tex_words[k].text, tex_words[k].slant, w, h, S, col, al, px);
    free(col); free(al);
    if (!ok) { free(px); return NULL; }
    if (nhitex == 8) { free(px); return NULL; }                  /* (a few words at one or two scales: never full in practice) */
    hitex[nhitex].hash = hs; hitex[nhitex].S = S; hitex[nhitex].px = px; nhitex++; return px;
}

/* ---------------------------------------------------------------- rasterizer ---- */
static inline int ifloor(double v) { int i = (int)v; return i - (v < i && i != INT32_MIN); }      /* (int)floor(v) without a call */
/* the columns of a row where w = a * x + b (x at the pixel's centre) can be 0 or more: cuts [*lo, *hi], one pixel wide of the mark (the exact test follows) */
static inline void span(double a, double b, int *lo, int *hi) {
    if (a == 0) return;
    double x = -(b + 1e-8) / a - 0.5;                          /* the exact test lets -1e-9 pass: on a nearly level edge that is many columns */
    if (a > 0) { if (x - 1 > *lo) *lo = x - 1 > *hi ? *hi + 1 : (int)(x - 1); }
    else if (x + 2 < *hi) *hi = x + 2 < *lo ? *lo - 1 : (int)(x + 2);
}
typedef struct { double x, y, z, iw, r, g, b, s, t; } SV;      /* screen vertex, attributes pre-divided by w */

static void uv_window(const Poly *p, int *u0, int *u1, int *v0, int *v1) {   /* the texels the polygon covers: first and last column / row */
    double s0 = p->v[0].s, s1 = s0, t0 = p->v[0].t, t1 = t0;
    for (int k = 1; k < p->n; k++) { s0 = fmin(s0, p->v[k].s); s1 = fmax(s1, p->v[k].s); t0 = fmin(t0, p->v[k].t); t1 = fmax(t1, p->v[k].t); }
    *u0 = (int)floor(s0); *u1 = (int)ceil(s1) - 1; *v0 = (int)floor(t0); *v1 = (int)ceil(t1) - 1;
    if (*u1 < *u0) *u1 = *u0; if (*v1 < *v0) *v1 = *v0;
}
static void raster_tri(const Poly *p, const SV *a, const SV *b, const SV *c, int front, int tex_on, int blend_on, TexCache *tce, const uint32_t *hi, int y_lo, int y_hi) {
    double area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    if (fabs(area) < 1e-9) return;
    const double inva = 1.0 / area;
    int minx = (int)floor(fmin(a->x, fmin(b->x, c->x))), maxx = (int)ceil(fmax(a->x, fmax(b->x, c->x)));
    int miny = (int)floor(fmin(a->y, fmin(b->y, c->y))), maxy = (int)ceil(fmax(a->y, fmax(b->y, c->y)));
    if (minx < 0) minx = 0; if (miny < 0) miny = 0; if (maxx > RW - 1) maxx = RW - 1; if (miny < y_lo) miny = y_lo; if (maxy > y_hi - 1) maxy = y_hi - 1;
    int alpha_p = (p->attr >> 16) & 31, mode = (p->attr >> 4) & 3, depth_eq = (p->attr >> 14) & 1;
    if (alpha_p == 0) alpha_p = 31;                          /* wire-frame: its lines (add_line) are solid */
    int use_tex = tex_on && ((p->texparam >> 26) & 7) != 0;
    int sw = 8 << ((p->texparam >> 20) & 7), th = 8 << ((p->texparam >> 23) & 7);
    int rs = (p->texparam >> 16) & 1, rt = (p->texparam >> 17) & 1, fs = (p->texparam >> 18) & 1, ft = (p->texparam >> 19) & 1;
    (void)front;
    int wu0 = 0, wu1 = 0, wv0 = 0, wv1 = 0; if (gx_smooth && cur_scale > 1) uv_window(p, &wu0, &wu1, &wv0, &wv1);
    const double a0 = (b->y - c->y) * inva, a1 = (c->y - a->y) * inva;
    for (int y = miny; y <= maxy; y++) {
        int xl = minx, xr = maxx; const double yc = y + 0.5, b0 = (b->x * (c->y - yc) - (b->y - yc) * c->x) * inva, b1 = (c->x * (a->y - yc) - (c->y - yc) * a->x) * inva;
        span(a0, b0, &xl, &xr); span(a1, b1, &xl, &xr); span(-a0 - a1, 1.0 - b0 - b1, &xl, &xr);
      for (int x = xl; x <= xr; x++) {
        double px = x + 0.5, py = yc;
        double w0 = ((b->x - px) * (c->y - py) - (b->y - py) * (c->x - px)) * inva;
        double w1 = ((c->x - px) * (a->y - py) - (c->y - py) * (a->x - px)) * inva;
        double w2 = 1.0 - w0 - w1;
        if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9) continue;
        double z = w0 * a->z + w1 * b->z + w2 * c->z;
        double d = (z + 1.0) * 0.5; if (d < 0 || d > 1) continue;
        int o = y * RW + x;
        if (depth_eq) { if (fabs(d - zbuf[o]) > 0.0002) continue; } else if (!(d < zbuf[o])) continue;
        double iw = w0 * a->iw + w1 * b->iw + w2 * c->iw; if (iw <= 0) continue;
        const double rin = 1.0 / iw;
        int ta = 31; double tr = 1, tg = 1, tb = 1;
        if (use_tex) {
            double s = (w0 * a->s + w1 * b->s + w2 * c->s) * rin, t = (w0 * a->t + w1 * b->t + w2 * c->t) * rin;
            uint16_t tc;
            #define WRAPUV(uu, vv) do { if ((unsigned)(uu) < (unsigned)sw && (unsigned)(vv) < (unsigned)th) break; if (rs) { int k = uu >= 0 ? uu / sw : -((-uu + sw - 1) / sw); int um = uu - k * sw; uu = (fs && (k & 1)) ? sw - 1 - um : um; } else { if (uu < 0) uu = 0; if (uu >= sw) uu = sw - 1; } \
                                       if (rt) { int k = vv >= 0 ? vv / th : -((-vv + th - 1) / th); int vm = vv - k * th; vv = (ft && (k & 1)) ? th - 1 - vm : vm; } else { if (vv < 0) vv = 0; if (vv >= th) vv = th - 1; } } while (0)
            if (hi) {                                          /* HD text: the word drawn again at this pass's scale */
                int S = cur_scale, u = ifloor(s * S), v = ifloor(t * S); if (u < 0) u = 0; if (v < 0) v = 0; if (u >= sw * S) u = sw * S - 1; if (v >= th * S) v = th * S - 1;
                uint32_t hv = hi[(size_t)v * sw * S + u]; tc = (uint16_t)(hv & 0x7FFF); ta = (int)(hv >> 16);
                tr = (tc & 31) / 31.0; tg = ((tc >> 5) & 31) / 31.0; tb = ((tc >> 10) & 31) / 31.0;
            } else if (gx_smooth && cur_scale > 1) {            /* Enhanced: bilinear filter of the colours of the four nearest texels */
                /* Coverage is the nearest texel's, as on the DS: the sprites are 8x8 cells cut from sheets with transparent gaps, and a blended alpha made the
                   cell borders half transparent (thin lines through every sprite). Only formats with a real alpha channel (A3I5, A5I3) blend it. */
                double fu = s - 0.5, fv = t - 0.5; int u0 = ifloor(fu), v0 = ifloor(fv); double ax = fu - u0, ay = fv - v0, sr = 0, sg = 0, sb = 0, sw4 = 0, sa = 0;
                int nu = ifloor(s), nv = ifloor(t), na = 0, fmt = (p->texparam >> 26) & 7;
                if (nu < wu0) nu = wu0; if (nu > wu1) nu = wu1; if (nv < wv0) nv = wv0; if (nv > wv1) nv = wv1;
                for (int k = 0; k < 4; k++) {
                    int uu = u0 + (k & 1), vv = v0 + (k >> 1); double wgt = ((k & 1) ? ax : 1 - ax) * ((k >> 1) ? ay : 1 - ay);
                    if (uu < wu0) uu = wu0; if (uu > wu1) uu = wu1; if (vv < wv0) vv = wv0; if (vv > wv1) vv = wv1;   /* stay inside the polygon's own cell of the sheet */
                    int is_near = uu == nu && vv == nv;
                    WRAPUV(uu, vv);
                    uint16_t c4; int a4 = texel_c(tce, p, uu, vv, &c4); double wa = wgt * a4;
                    if (is_near) na = a4;
                    sr += (c4 & 31) * wa; sg += ((c4 >> 5) & 31) * wa; sb += ((c4 >> 10) & 31) * wa; sw4 += wa; sa += wa;
                }
                if (!na) { int uu = nu, vv = nv; WRAPUV(uu, vv); uint16_t c4; na = texel_c(tce, p, uu, vv, &c4); }   /* the nearest texel was not among the four (clamped) */
                if (sw4 > 0) { tr = sr / sw4 / 31.0; tg = sg / sw4 / 31.0; tb = sb / sw4 / 31.0; } else { tr = tg = tb = 0; }
                ta = (fmt == 1 || fmt == 6) ? (int)(sa + 0.5) : na;
            } else {
                int u = ifloor(s), v = ifloor(t); WRAPUV(u, v);
                ta = texel_c(tce, p, u, v, &tc); if (!ta && mode != 1) continue;
                tr = (tc & 31) / 31.0; tg = ((tc >> 5) & 31) / 31.0; tb = ((tc >> 10) & 31) / 31.0;
            }
        }
        double r = (w0 * a->r + w1 * b->r + w2 * c->r) * rin, g = (w0 * a->g + w1 * b->g + w2 * c->g) * rin, bl = (w0 * a->b + w1 * b->b + w2 * c->b) * rin;
        if (use_tex) {
            if (mode == 1) { double k = ta / 31.0; r = tr * k + r * (1 - k); g = tg * k + g * (1 - k); bl = tb * k + bl * (1 - k); ta = 31; }
            else { r *= tr; g *= tg; bl *= tb; }
        }
        int pa = ta * alpha_p / 31; if (pa <= 0) continue;
        if (r < 0) r = 0; if (r > 1) r = 1; if (g < 0) g = 0; if (g > 1) g = 1; if (bl < 0) bl = 0; if (bl > 1) bl = 1;
        uint32_t R = (uint32_t)(r * 255), G = (uint32_t)(g * 255), B = (uint32_t)(bl * 255);
        uint32_t old = fbuf[o];
        uint32_t oa = (old >> 24) == 255 ? 31 : (old >> 24) / 8, na = (uint32_t)pa;
        if (pa < 31 && blend_on && oa) {                       /* blends with the 3D below; over nothing it keeps its alpha and the 2D engine blends it */
            R = (R * pa + ((old >> 16) & 255) * (31 - pa)) / 31; G = (G * pa + ((old >> 8) & 255) * (31 - pa)) / 31; B = (B * pa + (old & 255) * (31 - pa)) / 31;
            if (oa > na) na = oa;
        }
        fbuf[o] = (na >= 31 ? 0xFF000000u : na << 27) | (R << 16) | (G << 8) | B;
        if (pa >= 31 || ((p->attr >> 11) & 1)) zbuf[o] = (float)d;
      }
    }
}

typedef struct { Vtx v[10]; int n; } Clip;
static void clip_plane(Clip *c, int axis_z, int sign) {          /* keep points with w + sign*z >= 0 (z plane) or w > eps (axis_z == 2) */
    Clip o; o.n = 0;
    for (int i = 0; i < c->n; i++) {
        const Vtx *a = &c->v[i], *b = &c->v[(i + 1) % c->n];
        double da = axis_z == 2 ? a->w - 1e-4 : a->w + sign * a->z, db = axis_z == 2 ? b->w - 1e-4 : b->w + sign * b->z;
        if (da >= 0) o.v[o.n++] = *a;
        if ((da >= 0) != (db >= 0) && o.n < 10) {
            double t = da / (da - db); Vtx n; const double *pa = &a->x, *pb = &b->x; double *pn = &n.x;
            for (int k = 0; k < 9; k++) pn[k] = pa[k] + (pb[k] - pa[k]) * t;
            o.v[o.n++] = n;
        }
    }
    *c = o;
}

typedef struct { const Poly *p; SV a, b, c; int front, ylo, yhi; TexCache *tce; const uint32_t *hi; } Tri;      /* ylo, yhi: rows it can touch */
#define GX_BANDS 32                                             /* horizontal bands rasterized in parallel (also at 1x: the 3D runs inside the frame budget) */
static uint32_t clear_col; static float clear_z;
static Tri *tris; static int ntri, captri, tri_tex_on, tri_blend_on;
static void band_job(int band, void *arg) {                     /* every band sees all triangles in order, so the result equals the single-threaded one */
    (void)arg; int y0 = RH * band / GX_BANDS, y1 = RH * (band + 1) / GX_BANDS;
    for (int i = y0 * RW; i < y1 * RW; i++) { fbuf[i] = clear_col; zbuf[i] = clear_z; }      /* clearing the band is part of its job */
    for (int i = 0; i < ntri; i++) if (tris[i].ylo < y1 && tris[i].yhi >= y0) raster_tri(tris[i].p, &tris[i].a, &tris[i].b, &tris[i].c, tris[i].front, tri_tex_on, tri_blend_on, tris[i].tce, tris[i].hi, y0, y1);
}
static void add_tri(const Poly *p, const SV *a, const SV *b, const SV *c, int front, TexCache *tce, const uint32_t *hi) {
    if (ntri == captri) { captri = captri ? captri * 2 : 1024; tris = realloc(tris, sizeof(Tri) * captri); }
    Tri *t = &tris[ntri++]; t->p = p; t->a = *a; t->b = *b; t->c = *c; t->front = front; t->tce = tce; t->hi = hi;
    double lo = fmin(a->y, fmin(b->y, c->y)), hi_y = fmax(a->y, fmax(b->y, c->y)); t->ylo = lo < 0 ? 0 : lo > RH ? RH : (int)lo; t->yhi = hi_y > RH ? RH : hi_y < 0 ? 0 : (int)hi_y + 1;
}
/* An edge of a wire-frame polygon: a line one DS dot thick (cur_scale pixels), both end dots included, as two triangles. The strip is one dot wide across the
   line's longer direction, so at 1x every column (or row) gets exactly one pixel. a == b gives a single dot. */
static void add_line(const Poly *p, SV a, SV b, int front, TexCache *tce, const uint32_t *hi) {
    const double w = cur_scale, nudge = 1e-4;                /* vertices sit on whole dots: keeps the strip's edges off the pixel centres */
    int steep = fabs(b.y - a.y) > fabs(b.x - a.x);
    if (steep ? b.y < a.y : b.x < a.x) { SV t = a; a = b; b = t; }
    double len = steep ? b.y - a.y : b.x - a.x, ext = len > 1e-9 ? (steep ? b.x - a.x : b.y - a.y) / len * w * 0.5 : 0;     /* half a dot further at both ends */
    SV q[4] = { a, b, b, a };                                /* a and b are the dots' top left corners */
    if (steep) { q[0].x -= ext; q[1].x += ext; q[2].x += ext + w; q[3].x += w - ext; q[1].y += w; q[2].y += w; }
    else { q[0].y -= ext; q[1].y += ext; q[2].y += ext + w; q[3].y += w - ext; q[1].x += w; q[2].x += w; }
    for (int k = 0; k < 4; k++) { q[k].x += nudge; q[k].y += nudge; }
    add_tri(p, &q[0], &q[1], &q[2], front, tce, hi); add_tri(p, &q[0], &q[2], &q[3], front, tce, hi);
}
static void render_pass(int S) {
    set_pass(S);
    uint32_t cc = *(uint32_t *)(g_io + 0x350), cd = *(uint16_t *)(g_io + 0x354) & 0x7FFF;
    uint32_t ccol = cc & 0x7FFF, calpha = (cc >> 16) & 31;
    uint32_t bg = calpha ? (0xFF000000u | (((ccol & 31) * 255 / 31) << 16) | ((((ccol >> 5) & 31) * 255 / 31) << 8) | (((ccol >> 10) & 31) * 255 / 31)) : 0;
    ntri = 0; clear_col = bg; clear_z = cd / 32767.0f;
    uint32_t d3 = *(uint32_t *)(g_io + 0x60); int tex_on = d3 & 1, blend_on = (d3 >> 3) & 1;
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < rnpoly; i++) {
        Poly *p = &rpolys[i]; int alpha = (p->attr >> 16) & 31, trans = alpha > 0 && alpha < 31, wire = alpha == 0;
        if (trans != pass) continue;
        Clip c; c.n = p->n; memcpy(c.v, p->v, p->n * sizeof(Vtx));
        clip_plane(&c, 2, 0); if (c.n < 3) continue;
        clip_plane(&c, 0, 1); if (c.n < 3) continue;
        clip_plane(&c, 0, -1); if (c.n < 3) continue;
        SV s[10];
        for (int k = 0; k < c.n; k++) {
            const Vtx *v = &c.v[k]; double iw = 1.0 / v->w;
            double xn = v->x * iw, yn = v->y * iw;
            s[k].x = cur_scale * (rvp_x1 + (xn + 1) * 0.5 * (double)(rvp_x2 - rvp_x1 + 1));
            s[k].y = cur_scale * (192.0 - (rvp_y1 + (yn + 1) * 0.5 * (double)(rvp_y2 - rvp_y1 + 1)));      /* viewport y 0 is the bottom edge of line 191 */
            s[k].z = v->z * iw; s[k].iw = iw; s[k].r = v->r * iw; s[k].g = v->g * iw; s[k].b = v->b * iw; s[k].s = v->s * iw; s[k].t = v->t * iw;
        }
        double area = 0; for (int k = 0; k < c.n; k++) { const SV *a = &s[k], *b = &s[(k + 1) % c.n]; area += a->x * b->y - b->x * a->y; }
        int front = area < 0;                                    /* y is flipped: CCW in NDC is negative here */
        if (wire && fabs(area) < 1e-6) {}                        /* a line segment (a vertex twice) has no front or back: always drawn */
        else if (front ? !((p->attr >> 7) & 1) : !((p->attr >> 6) & 1)) continue;
        { static long want = -2; if (want == -2) want = getenv("DBZ_POLYDUMP") ? atol(getenv("DBZ_POLYDUMP")) : -1;
          extern unsigned long long rt_frame_no; static long dumped_frame = -1; if (S == 1 && want >= 0 && (long)rt_frame_no >= want && (dumped_frame < 0 || dumped_frame == gx_frames)) { dumped_frame = gx_frames; double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9; for (int k = 0; k < c.n; k++) { if (s[k].x < x0) x0 = s[k].x; if (s[k].x > x1) x1 = s[k].x; if (s[k].y < y0) y0 = s[k].y; if (s[k].y > y1) y1 = s[k].y; }
            if (getenv("DBZ_TEXDUMP") && ((p->texparam >> 26) & 7)) { int tw = 8 << ((p->texparam >> 20) & 7), th = 8 << ((p->texparam >> 23) & 7); char fn[200]; snprintf(fn, sizeof fn, "dev/out/tex_%08X_%X.ppm", p->texparam, p->pltt);
              FILE *tf = fopen(fn, "rb"); if (tf) fclose(tf); else if ((tf = fopen(fn, "wb"))) { fprintf(tf, "P6\n%d %d\n255\n", tw, th); for (int yy = 0; yy < th; yy++) for (int xx = 0; xx < tw; xx++) { uint16_t cc = 0; int aa = texel(p, xx, yy, &cc); if (!aa) { fputc(255, tf); fputc(0, tf); fputc(255, tf); } else { fputc((cc & 31) * 255 / 31, tf); fputc(((cc >> 5) & 31) * 255 / 31, tf); fputc(((cc >> 10) & 31) * 255 / 31, tf); } } fclose(tf); } }
            fprintf(stderr, "[poly] #%d n%d attr %08X (alpha %d mode %d) tex %08X fmt %d %dx%d pltt %X bbox %.0f,%.0f-%.0f,%.0f z %.3f col %.2f,%.2f,%.2f\n", i, c.n, p->attr, (p->attr >> 16) & 31, (p->attr >> 4) & 3, p->texparam, (p->texparam >> 26) & 7, 8 << ((p->texparam >> 20) & 7), 8 << ((p->texparam >> 23) & 7), p->pltt, x0, y0, x1, y1, s[0].z, s[0].r / s[0].iw, s[0].g / s[0].iw, s[0].b / s[0].iw); } }
        TexCache *tce = tex_on && ((p->texparam >> 26) & 7) ? tcache_get(p) : NULL;
        const uint32_t *hi = tex_on && ((p->texparam >> 26) & 7) && S > 1 ? hires_word(p, S) : NULL;
        if (wire) { for (int k = 0; k < c.n; k++) add_line(p, s[k], s[(k + 1) % c.n], front, tce, hi); continue; }      /* alpha 0: only the edges, the inside stays empty */
        for (int k = 1; k + 1 < c.n; k++) add_tri(p, &s[0], &s[k], &s[k + 1], front, tce, hi);
    }
    tri_tex_on = tex_on; tri_blend_on = blend_on;
    rt_par_run(band_job, NULL, GX_BANDS);
}

static void render_frame(void) {
    ensure_buffers(); tc_gen++;
    if (gx_scale > 1) render_pass(gx_scale);                      /* hi-res picture for Enhanced mode */
    render_pass(1);                                               /* the DS-resolution frame the 2D compositor uses: identical to Classic mode */
}

/* ---------------------------------------------------------------- command processor ---- */
static const uint8_t cmd_params[256] = {
    [0x10] = 1, [0x12] = 1, [0x13] = 1, [0x14] = 1, [0x16] = 16, [0x17] = 12, [0x18] = 16, [0x19] = 12, [0x1A] = 9, [0x1B] = 3, [0x1C] = 3,
    [0x20] = 1, [0x21] = 1, [0x22] = 1, [0x23] = 2, [0x24] = 1, [0x25] = 1, [0x26] = 1, [0x27] = 1, [0x28] = 1, [0x29] = 1, [0x2A] = 1, [0x2B] = 1,
    [0x30] = 1, [0x31] = 1, [0x32] = 1, [0x33] = 1, [0x34] = 32, [0x40] = 1, [0x50] = 1, [0x60] = 1, [0x70] = 3, [0x71] = 2, [0x72] = 1 };
static int valid_cmd(int c) { return c == 0 || c == 0x11 || c == 0x15 || c == 0x41 || cmd_params[c]; }
static int sext(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }
uint32_t gx_cmd_count[256];

static void exec(int c, const uint32_t *p) {
    gx_cmd_count[c]++;
    switch (c) {
    case 0x10: mode_ = p[0] & 3; break;
    case 0x11: if (mode_ == 0) sproj_s = mproj; else if (mode_ == 3) stex_s = mtex; else { if (sp_pos < 31) { spos[sp_pos] = mpos; svec[sp_pos] = mvec; } else gxstat_err = 1; sp_pos++; } break;
    case 0x12: { int n = sext(p[0], 6); if (mode_ == 0) { mproj = sproj_s; clip_dirty = 1; } else if (mode_ == 3) mtex = stex_s; else { sp_pos -= n; if (sp_pos < 0 || sp_pos > 30) { gxstat_err = 1; if (sp_pos < 0) sp_pos = 0; if (sp_pos > 30) sp_pos = 30; } mpos = spos[sp_pos]; mvec = svec[sp_pos]; clip_dirty = 1; } break; }
    case 0x13: { int i = p[0] & 31; if (mode_ == 0) sproj_s = mproj; else if (mode_ == 3) stex_s = mtex; else if (i < 31) { spos[i] = mpos; svec[i] = mvec; } break; }
    case 0x14: { int i = p[0] & 31; if (mode_ == 0) { mproj = sproj_s; } else if (mode_ == 3) mtex = stex_s; else if (i < 31) { mpos = spos[i]; mvec = svec[i]; } clip_dirty = 1; break; }
    case 0x15: { Mat i; ident(&i); load(&i); break; }
    case 0x16: { Mat a; for (int k = 0; k < 16; k++) a.m[k] = fx(p[k]); load(&a); break; }
    case 0x17: { Mat a; ident(&a); for (int col = 0; col < 4; col++) for (int r = 0; r < 3; r++) a.m[col * 4 + r] = fx(p[col * 3 + r]); load(&a); break; }
    case 0x18: { Mat a; for (int k = 0; k < 16; k++) a.m[k] = fx(p[k]); apply(&a); break; }
    case 0x19: { Mat a; ident(&a); for (int col = 0; col < 4; col++) for (int r = 0; r < 3; r++) a.m[col * 4 + r] = fx(p[col * 3 + r]); apply(&a); break; }
    case 0x1A: { Mat a; ident(&a); for (int col = 0; col < 3; col++) for (int r = 0; r < 3; r++) a.m[col * 4 + r] = fx(p[col * 3 + r]); apply(&a); break; }
    case 0x1B: { Mat a; ident(&a); a.m[0] = fx(p[0]); a.m[5] = fx(p[1]); a.m[10] = fx(p[2]); Mat *cm = cur_mat(); *cm = mul(cm, &a); clip_dirty = 1; break; }   /* vector matrix is not scaled */
    case 0x1C: { Mat a; ident(&a); a.m[12] = fx(p[0]); a.m[13] = fx(p[1]); a.m[14] = fx(p[2]); apply(&a); break; }
    case 0x20: cr = (p[0] & 31) / 31.0; cg = ((p[0] >> 5) & 31) / 31.0; cb = ((p[0] >> 10) & 31) / 31.0; break;
    case 0x21: light_vertex(sext(p[0], 10) / 512.0, sext(p[0] >> 10, 10) / 512.0, sext(p[0] >> 20, 10) / 512.0); break;
    case 0x22: tex_s = sext(p[0], 16); tex_t = sext(p[0] >> 16, 16); break;
    case 0x23: vx = sext(p[0], 16) / 4096.0; vy = sext(p[0] >> 16, 16) / 4096.0; vz = sext(p[1], 16) / 4096.0; add_vertex(); break;
    case 0x24: vx = sext(p[0], 10) / 64.0; vy = sext(p[0] >> 10, 10) / 64.0; vz = sext(p[0] >> 20, 10) / 64.0; add_vertex(); break;
    case 0x25: vx = sext(p[0], 16) / 4096.0; vy = sext(p[0] >> 16, 16) / 4096.0; add_vertex(); break;
    case 0x26: vx = sext(p[0], 16) / 4096.0; vz = sext(p[0] >> 16, 16) / 4096.0; add_vertex(); break;
    case 0x27: vy = sext(p[0], 16) / 4096.0; vz = sext(p[0] >> 16, 16) / 4096.0; add_vertex(); break;
    case 0x28: vx += sext(p[0], 10) / 4096.0; vy += sext(p[0] >> 10, 10) / 4096.0; vz += sext(p[0] >> 20, 10) / 4096.0; add_vertex(); break;
    case 0x29: cur_attr = p[0]; break;
    case 0x2A: cur_texparam = p[0]; break;
    case 0x2B: cur_pltt = p[0] & 0x1FFF; break;
    case 0x30: dif_amb = p[0]; if (p[0] & 0x8000) { cr = (p[0] & 31) / 31.0; cg = ((p[0] >> 5) & 31) / 31.0; cb = ((p[0] >> 10) & 31) / 31.0; } break;
    case 0x31: spe_emi = p[0]; break;
    case 0x32: { int i = p[0] >> 30; double x = sext(p[0], 10) / 512.0, y = sext(p[0] >> 10, 10) / 512.0, z = sext(p[0] >> 20, 10) / 512.0;
        light_dir[i][0] = mvec.m[0] * x + mvec.m[4] * y + mvec.m[8] * z; light_dir[i][1] = mvec.m[1] * x + mvec.m[5] * y + mvec.m[9] * z; light_dir[i][2] = mvec.m[2] * x + mvec.m[6] * y + mvec.m[10] * z; break; }
    case 0x33: light_col[p[0] >> 30] = p[0] & 0x7FFF; break;
    case 0x40: begin_type = p[0] & 3; vcount = 0; qs_n = 0; break;
    case 0x41: begin_type = -1; break;
    case 0x50: swap_pending = 1; break;
    case 0x60: vp_x1 = p[0] & 255; vp_y1 = (p[0] >> 8) & 255; vp_x2 = (p[0] >> 16) & 255; vp_y2 = (p[0] >> 24) & 255; break;
    case 0x70: *(uint32_t *)(g_io + 0x600) |= 1; break;       /* BOX_TEST: always visible */
    default: break;
    }
}

static void feed(int c, uint32_t v) {
    if (nparams == 0 && cmd_params[c] == 0) { exec(c, params); return; }
    params[nparams++] = v;
    if (nparams >= cmd_params[c]) { exec(c, params); nparams = 0; }
}

void gx_write_fifo(uint32_t v) {                               /* word written to GXFIFO (packed commands) or a parameter of the pending command */
    if (cmd_i < cmd_n) {                                       /* parameter of the current packed command */
        int c = (cmd_pending[cmd_i] & 0xFF);
        params[nparams++] = v;
        if (nparams >= cmd_params[c]) { exec(c, params); nparams = 0; cmd_i++; }
        while (cmd_i < cmd_n && cmd_params[cmd_pending[cmd_i] & 0xFF] == 0) { exec(cmd_pending[cmd_i] & 0xFF, params); cmd_i++; }
        return;
    }
    cmd_n = 0; cmd_i = 0;
    for (int k = 0; k < 4; k++) { int c = (v >> (8 * k)) & 0xFF; if (c == 0) continue; if (!valid_cmd(c)) continue; cmd_pending[cmd_n++] = (uint32_t)c; }
    nparams = 0;
    while (cmd_i < cmd_n && cmd_params[cmd_pending[cmd_i] & 0xFF] == 0) { exec(cmd_pending[cmd_i] & 0xFF, params); cmd_i++; }
}

void gx_write_port(uint32_t off, uint32_t v) {                 /* direct command port 0x04000440 + 4*(cmd-0x10) */
    int c = (int)((off - 0x400) >> 2);
    if (c < 0x10 || c > 0x72 || !valid_cmd(c)) return;
    if (cmd_params[c] == 0) { exec(c, params); return; }
    feed(c, v);
}

/* SWAP_BUFFERS takes effect at the start of VBlank: the finished polygon list (and its viewport) is latched and the game
   starts filling the other list. The picture is drawn later, at line 215, as on the hardware (GBATEK: rendering starts
   48 lines before the display): the game uploads the textures that belong to the list in its VBlank handler, so a
   picture drawn at line 192 showed the new shapes with the previous frame's textures. */
void gx_vblank(void) {                                         /* called at the start of VBlank: finish a pending SWAP_BUFFERS */
    if (swap_pending) {
        swap_pending = 0;
        Poly *t = polys; polys = rpolys; rpolys = t; rnpoly = npoly; npoly = 0; sp_pos = 0;
        rvp_x1 = vp_x1; rvp_y1 = vp_y1; rvp_x2 = vp_x2; rvp_y2 = vp_y2; raster_pending = 1;
    }
}
void gx_render_line(void) {                                    /* called at line 215: draw the latched list */
    if (!raster_pending) return;
    raster_pending = 0; rt_video_state(&g_io, &g_pal, &g_vram, &g_oam); g_vram = rt_vram_banks();
    render_frame();
    static int dbg = -1; if (dbg < 0) dbg = getenv("DBZ_GXDBG") != NULL;
    if (dbg && (gx_frames % 100) == 0) {
        int px = 0; for (int i = 0; i < 256 * 192; i++) if ((gx_frame[i] & 0xFFFFFF)) px++;
        fprintf(stderr, "[gx] frame %d polys %d lit px %d dispcnt %08X d3 %08X vramcnt %02X %02X %02X %02X %02X %02X %02X vp %u,%u-%u,%u\n", gx_frames, rnpoly, px, *(uint32_t *)g_io, *(uint32_t *)(g_io + 0x60), g_io[0x240], g_io[0x241], g_io[0x242], g_io[0x243], g_io[0x244], g_io[0x245], g_io[0x246], vp_x1, vp_y1, vp_x2, vp_y2);
        for (int i = 0; i < rnpoly && i < 3; i++) { Poly *q = &rpolys[i]; fprintf(stderr, "  poly %d n%d attr %08X tex %08X pltt %X:", i, q->n, q->attr, q->texparam, q->pltt); for (int k = 0; k < q->n; k++) fprintf(stderr, " (%.2f %.2f %.2f w%.2f | %.1f %.1f)", q->v[k].x, q->v[k].y, q->v[k].z, q->v[k].w, q->v[k].s, q->v[k].t); fprintf(stderr, "\n"); }
    }
    gx_frames++;
}

uint32_t gx_read(uint32_t off) {
    if (off == 0x600) return 0x06000000u | ((uint32_t)(sp_pos & 31) << 8) | (gxstat_err << 15) | (gxstat_irq << 30) | (*(uint32_t *)(g_io + 0x600) & 1);
    if (off >= 0x640 && off < 0x680) { if (clip_dirty) { clipm = mul(&mproj, &mpos); clip_dirty = 0; } return (uint32_t)(int32_t)(clipm.m[(off - 0x640) >> 2] * 4096.0); }
    if (off >= 0x680 && off < 0x6A4) { int k = (int)((off - 0x680) >> 2); return (uint32_t)(int32_t)(mvec.m[(k / 3) * 4 + k % 3] * 4096.0); }
    return *(uint32_t *)(g_io + off);
}
void gx_write_stat(uint32_t v) { gxstat_irq = v >> 30; if (v & 0x8000) gxstat_err = 0; }
int gx_irq_mode(void) { return (int)gxstat_irq; }

/* snapshots: the command processor, matrices, lights and both polygon lists (entries past a list's end are written as zeros: never read) */
static void snap_polys(Snap *s, Poly *p, int n) {
    static const Poly zero;
    for (int i = 0; i < MAXPOLY; i++) { if (s->loading || i < n) snap_bytes(s, &p[i], sizeof p[i]); else snap_bytes(s, (void *)&zero, sizeof zero); }
}
void gx_snap(Snap *s) {
    SNAP(s, mproj); SNAP(s, mpos); SNAP(s, mvec); SNAP(s, mtex); SNAP(s, spos); SNAP(s, svec); SNAP(s, sproj_s); SNAP(s, stex_s); SNAP(s, mode_); SNAP(s, sp_pos);
    SNAP(s, clipm); SNAP(s, clip_dirty); SNAP(s, cmd_pending); SNAP(s, cmd_n); SNAP(s, cmd_i); SNAP(s, params); SNAP(s, nparams); SNAP(s, cur_cmd);
    SNAP(s, vx); SNAP(s, vy); SNAP(s, vz); SNAP(s, cr); SNAP(s, cg); SNAP(s, cb); SNAP(s, tex_s); SNAP(s, tex_t); SNAP(s, cur_attr); SNAP(s, cur_texparam); SNAP(s, cur_pltt);
    SNAP(s, begin_type); SNAP(s, vcount); SNAP(s, strip); SNAP(s, qs); SNAP(s, tstrip); SNAP(s, qs_n); SNAP(s, dif_amb); SNAP(s, spe_emi); SNAP(s, light_dir); SNAP(s, light_col);
    SNAP(s, vp_x1); SNAP(s, vp_y1); SNAP(s, vp_x2); SNAP(s, vp_y2); SNAP(s, swap_pending); SNAP(s, gxstat_irq); SNAP(s, gxstat_err);
    int a_fills = polys == poly_a; SNAP(s, a_fills); SNAP(s, npoly); SNAP(s, rnpoly);
    SNAP_OK(s, npoly >= 0 && npoly <= MAXPOLY && rnpoly >= 0 && rnpoly <= MAXPOLY);
    if (s->loading) { polys = a_fills ? poly_a : poly_b; rpolys = a_fills ? poly_b : poly_a; if (npoly < 0 || npoly > MAXPOLY) npoly = 0; if (rnpoly < 0 || rnpoly > MAXPOLY) rnpoly = 0; }
    snap_polys(s, polys, npoly); snap_polys(s, rpolys, rnpoly);
    for (int i = 0; i < npoly; i++) SNAP_OK(s, polys[i].n >= 0 && polys[i].n <= 4);
    for (int i = 0; i < rnpoly; i++) SNAP_OK(s, rpolys[i].n >= 0 && rpolys[i].n <= 4);
    SNAP_OK(s, mode_ >= 0 && mode_ <= 3 && sp_pos >= 0 && sp_pos <= 31 && cmd_n >= 0 && cmd_n <= 4 && cmd_i >= 0 && cmd_i <= cmd_n && nparams >= 0 && nparams < 32 &&
               begin_type >= -1 && begin_type <= 3 && vcount >= 0 && vcount < 0x1000000 &&      /* it counts on: it must not wrap */
               qs_n >= 0 && qs_n <= 3);
    SNAP(s, rvp_x1); SNAP(s, rvp_y1); SNAP(s, rvp_x2); SNAP(s, rvp_y2); SNAP(s, raster_pending); SNAP(s, gx_frame); SNAP(s, gx_frames);
}
/* after a load: gx_frame (the DS-size 3D picture) came from the snapshot; the hi-res one of Enhanced mode is drawn again from the latched list */
void gx_after_load(void) {
    rt_video_state(&g_io, &g_pal, &g_vram, &g_oam); g_vram = rt_vram_banks();
    ensure_buffers(); tc_gen++;
    if (gx_scale > 1) render_pass(gx_scale);
}
