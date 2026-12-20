#pragma once
#include <stdint.h>
#include <stddef.h>

#include "pages.h"
#include "shared.h"

#define NEWS_MAX_TITLES 64

typedef struct news_title {
    uint16_t page;
    char text[PAGE_COLS + 1];
} news_title_t;

size_t news_get_titles(page_t *page, news_title_t *titles, size_t count, size_t max);
int news_print_updates(void);
