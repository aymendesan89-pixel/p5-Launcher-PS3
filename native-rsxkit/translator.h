/* SPDX-License-Identifier: MIT */
#ifndef P5_TRANSLATOR_H
#define P5_TRANSLATOR_H

#include <stddef.h>

int translator_init(void);
void translator_shutdown(void);
const char *translator_last_error(void);
int translator_translate(const char *utf8_text, const char *target_language,
                         char *utf8_output, size_t output_capacity);

#endif
