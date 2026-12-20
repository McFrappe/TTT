#pragma once
#include <stdint.h>

#include "pages.h"

const char *glyphs_get(uint32_t id, page_token_attr_t bg);
void glyphs_load(page_t *page);
