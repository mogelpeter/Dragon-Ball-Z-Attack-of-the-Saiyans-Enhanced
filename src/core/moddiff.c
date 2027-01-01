/* Changes to a file of the game without the file itself, see moddiff.h. GPL-3.0-or-later. */
#include "moddiff.h"
#include <stdlib.h>
#include <string.h>

enum { HEAD = 24, MIN = 16, TRIES = 48 };      /* a shorter match than MIN bytes is not worth its 8 bytes; places looked at for each */
static uint32_t g32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void p32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static uint32_t fnv(const uint8_t *p, size_t n) { uint32_t h = 0x811C9DC5u; for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193u; return h; }
static uint32_t key(const uint8_t *p, int bits) { uint32_t h = (g32(p) ^ (g32(p + 4) * 0x85EBCA77u)) * 0x9E3779B1u; return (h ^ h >> 15) * 0xC2B2AE3Du >> (32 - bits); }
static size_t same(const uint8_t *a, size_t an, const uint8_t *b, size_t bn) { size_t m = an < bn ? an : bn, i = 0; while (i < m && a[i] == b[i]) i++; return i; }

uint8_t *diff_make(const char *base, const uint8_t *old, size_t old_n, const uint8_t *now, size_t now_n, size_t *n, size_t *own) {
    size_t bl = strlen(base); if (!bl || bl > 255 || old_n > DIFF_MAX || now_n > DIFF_MAX) return NULL;
    int bits = 12; while (bits < 24 && ((size_t)1 << bits) < old_n) bits++;
    uint32_t *first = calloc((size_t)1 << bits, sizeof *first), *next = malloc((old_n + 1) * sizeof *next);      /* places + 1 of 8 bytes with the same key, a chain of each */
    uint8_t *d = malloc(HEAD + bl + now_n + now_n / 2 + 16);           /* worst case: a 1 byte literal (5) before every copy of 16 (8) */
    if (!first || !next || !d) { free(first); free(next); free(d); return NULL; }
    for (size_t i = old_n >= 8 ? old_n - 7 : 0; i--; ) { uint32_t k = key(old + i, bits); if (i + 1 < old_n && first[k] == i + 2 && !memcmp(old + i, old + i + 1, 8)) { next[i] = next[i + 1]; first[k] = (uint32_t)i + 1; continue; } next[i] = first[k]; first[k] = (uint32_t)i + 1; }      /* (of a run of one byte only the start) */
    memcpy(d, "dDIF\1", 5); d[5] = (uint8_t)bl; d[6] = d[7] = 0; p32(d + 8, (uint32_t)old_n); p32(d + 12, fnv(old, old_n)); p32(d + 16, (uint32_t)now_n); p32(d + 20, fnv(now, now_n));
    memcpy(d + HEAD, base, bl);
    size_t o = HEAD + bl, lit = 0, i = 0; ptrdiff_t shift = 0; *own = 0;      /* now[lit..i) is not written yet; shift: where the last copy came from */
    while (i < now_n) {
        size_t at = (size_t)((ptrdiff_t)i + shift), len = at < old_n ? same(old + at, old_n - at, now + i, now_n - i) : 0;
        if (len < 256 && i + 8 <= now_n) { int t = TRIES; for (uint32_t l = first[key(now + i, bits)]; l && t--; l = next[l - 1]) { size_t k = same(old + l - 1, old_n - (l - 1), now + i, now_n - i); if (k > len + 8 || (len < MIN && k > len)) { len = k; at = l - 1; } } }
        if (len < MIN) { i++; continue; }
        while (i > lit && at && old[at - 1] == now[i - 1]) { i--; at--; len++; }      /* (it began earlier) */
        if (i > lit) { p32(d + o, (uint32_t)(i - lit)); memcpy(d + o + 4, now + lit, i - lit); o += 4 + i - lit; *own += i - lit; }
        p32(d + o, (uint32_t)len | 0x80000000u); p32(d + o + 4, (uint32_t)at); o += 8; shift = (ptrdiff_t)at - (ptrdiff_t)i; lit = i += len;
    }
    if (i > lit) { p32(d + o, (uint32_t)(i - lit)); memcpy(d + o + 4, now + lit, i - lit); o += 4 + i - lit; *own += i - lit; }
    free(first); free(next); *n = o; return d;
}
int diff_base(const uint8_t *d, size_t n, char path[256]) {
    if (n < HEAD || memcmp(d, "dDIF\1", 5) || !d[5] || n - HEAD < d[5]) return 0;
    memcpy(path, d + HEAD, d[5]); path[d[5]] = 0; return strlen(path) == d[5];
}
uint8_t *diff_apply(const uint8_t *d, size_t n, const uint8_t *old, size_t old_n, size_t *now_n) {
    char path[256]; if (!diff_base(d, n, path) || g32(d + 8) != old_n || g32(d + 12) != fnv(old, old_n)) return NULL;
    size_t want = g32(d + 16), have = 0, p = HEAD + d[5]; if (want > DIFF_MAX) return NULL;
    uint8_t *r = malloc(want + 1); if (!r) return NULL;
    while (have < want) {
        if (n - p < 4) break;
        uint32_t w = g32(d + p); size_t k = w & 0x7FFFFFFF; p += 4; if (!k || k > want - have) break;
        if (w >> 31) { if (n - p < 4) break; size_t at = g32(d + p); p += 4; if (at > old_n || k > old_n - at) break; memcpy(r + have, old + at, k); }
        else { if (k > n - p) break; memcpy(r + have, d + p, k); p += k; }
        have += k;
    }
    if (have != want || p != n || fnv(r, want) != g32(d + 20)) { free(r); return NULL; }
    r[want] = 0; *now_n = want; return r;
}
