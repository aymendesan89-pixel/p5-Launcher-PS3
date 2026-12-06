/* SPDX-License-Identifier: MIT */
#ifndef P5_PNG_COVER_H
#define P5_PNG_COVER_H
#include <stdint.h>
int png_cover_load_rgba(const char *path,uint8_t **out,uint32_t *out_w,uint32_t *out_h);
#endif
