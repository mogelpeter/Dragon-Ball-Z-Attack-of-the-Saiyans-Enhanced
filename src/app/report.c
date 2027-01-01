/* The bug report's file: a zip (stored, no compression: pictures and snapshots are packed already) that any program opens. GPL-3.0-or-later. */
#include "report.h"
#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#endif

static void p16(uint8_t *b, unsigned v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *b, uint32_t v) { p16(b, v & 0xFFFF); p16(b + 2, v >> 16); }

int zip_open(Zip *z, const char *path) {
    memset(z, 0, sizeof *z); z->f = fopen(path, "wb");
    time_t now = time(NULL); struct tm *t = localtime(&now);
    if (t) { z->time = (unsigned)(t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2); z->date = (unsigned)((t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 | t->tm_mday); }
    return z->f != NULL;
}
void zip_add(Zip *z, const char *name, const void *data, size_t n) {
    if (!z->f || z->n == ZIP_MAX) { z->err = 1; return; }
    size_t nl = strlen(name); if (nl >= sizeof z->e[0].name || n > 0x7FFFFFFF - z->pos) { z->err = 1; return; }
    uint32_t crc = SDL_crc32(0, data, n); uint8_t h[30] = { 'P', 'K', 3, 4, 20, 0, 0, 8 };      /* (8: names are UTF-8) */
    p16(h + 10, z->time); p16(h + 12, z->date); p32(h + 14, crc); p32(h + 18, (uint32_t)n); p32(h + 22, (uint32_t)n); p16(h + 26, (unsigned)nl);
    memcpy(z->e[z->n].name, name, nl + 1); z->e[z->n].crc = crc; z->e[z->n].size = (uint32_t)n; z->e[z->n].ofs = z->pos; z->n++;
    if (fwrite(h, 1, 30, z->f) != 30 || fwrite(name, 1, nl, z->f) != nl || fwrite(data, 1, n, z->f) != n) z->err = 1;
    z->pos += 30 + (uint32_t)nl + (uint32_t)n;
}
int zip_add_file(Zip *z, const char *name, const char *path) {
    size_t n = 0; void *d = SDL_LoadFile(path, &n); if (!d) return 0;
    zip_add(z, name, d, n); SDL_free(d); return 1;
}
int path_is_link(const char *path) {
#ifdef _WIN32
    wchar_t w[1500]; if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1500)) return 1;
    WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW(w, &d); if (h == INVALID_HANDLE_VALUE) return 1;
    FindClose(h); return (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(d.dwReserved0);      /* (files in OneDrive are reparse points too, but no links) */
#else
    struct stat st; return lstat(path, &st) != 0 || S_ISLNK(st.st_mode);
#endif
}
int zip_close(Zip *z) {
    if (!z->f) return 0;
    uint32_t start = z->pos, len = 0;
    for (int i = 0; i < z->n; i++) {
        uint8_t h[46] = { 'P', 'K', 1, 2, 20, 0, 20, 0, 0, 8 }; size_t nl = strlen(z->e[i].name);
        p16(h + 12, z->time); p16(h + 14, z->date); p32(h + 16, z->e[i].crc); p32(h + 20, z->e[i].size); p32(h + 24, z->e[i].size); p16(h + 28, (unsigned)nl); p32(h + 42, z->e[i].ofs);
        if (fwrite(h, 1, 46, z->f) != 46 || fwrite(z->e[i].name, 1, nl, z->f) != nl) z->err = 1;
        len += 46 + (uint32_t)nl;
    }
    uint8_t h[22] = { 'P', 'K', 5, 6 }; p16(h + 8, (unsigned)z->n); p16(h + 10, (unsigned)z->n); p32(h + 12, len); p32(h + 16, start);
    if (fwrite(h, 1, 22, z->f) != 22) z->err = 1;
    if (fclose(z->f)) z->err = 1;
    z->f = NULL; return !z->err;
}
