/* A small zip writer for the bug report (Help > Report a bug). GPL-3.0-or-later. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

#define ZIP_MAX 16
typedef struct { FILE *f; uint32_t pos; unsigned time, date; int n, err; struct { char name[64]; uint32_t crc, size, ofs; } e[ZIP_MAX]; } Zip;
int zip_open(Zip *z, const char *path);                                  /* 1 = ok */
void zip_add(Zip *z, const char *name, const void *data, size_t n);
int zip_add_file(Zip *z, const char *name, const char *path);            /* 0 = the file is not there */
int zip_close(Zip *z);                                                   /* 1 = everything was written */
