#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

bool avatar_store_assets(const uint8_t *pack, size_t size);
FILE *avatar_open_assets(size_t *size);

#ifdef __cplusplus
}
#endif
