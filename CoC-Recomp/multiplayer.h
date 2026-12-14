#pragma once
#include <stddef.h>

int coc_mp_configure(void);
int coc_mp_active(void);
int coc_mp_arena_path(const char *relative, char *output, size_t size);
