#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glyphs.h"
#include "gif.h"
#include "api.h"

#define GLYPH_URL_FORMAT      "https://l.texttv.nu/storage/chars/%u.gif"
#define GLYPH_URL_SIZE        64
#define GLYPH_CACHE_SIZE      1024
#define GLYPH_FAILED          -1
#define GLYPH_COLUMNS         2
#define GLYPH_ROWS            3
#define COLOR_DISTANCE_LIMIT  192
#define SEXTANT_FULL          63
#define SEXTANT_LEFT          21
#define SEXTANT_RIGHT         42
#define SEXTANT_FIRST         0x1FB00
#define BLOCK_FULL            0x2588
#define BLOCK_LEFT            0x258C
#define BLOCK_RIGHT           0x2590
#define UTF8_MAX_LENGTH       4
#define TOP_LEFT              0x01
#define TOP_RIGHT             0x02
#define BOTTOM_LEFT           0x10
#define BOTTOM_RIGHT          0x20
#define NO_SEXTANT_TERMINAL   "Apple_Terminal"

typedef struct glyph_entry {
    uint32_t id;
    int8_t mask;
} glyph_entry_t;

static glyph_entry_t cache[GLYPH_CACHE_SIZE];
static char utf8_buf[UTF8_MAX_LENGTH + 1];

static void get_background_rgb(page_token_attr_t bg, int rgb[3]) {
    rgb[0] = bg == PAGE_TOKEN_ATTR_BG_WHITE || bg == PAGE_TOKEN_ATTR_BG_YELLOW || bg == PAGE_TOKEN_ATTR_BG_RED ? 255 : 0;
    rgb[1] = bg == PAGE_TOKEN_ATTR_BG_WHITE || bg == PAGE_TOKEN_ATTR_BG_YELLOW || bg == PAGE_TOKEN_ATTR_BG_GREEN || bg == PAGE_TOKEN_ATTR_BG_CYAN ? 255 : 0;
    rgb[2] = bg == PAGE_TOKEN_ATTR_BG_WHITE || bg == PAGE_TOKEN_ATTR_BG_BLUE || bg == PAGE_TOKEN_ATTR_BG_CYAN ? 255 : 0;
}

static bool is_foreground_pixel(gif_image_t *image, int x, int y, int bg_rgb[3]) {
    uint8_t *color = image->palette[image->pixels[y * image->width + x]];
    int distance = abs(color[0] - bg_rgb[0]) + abs(color[1] - bg_rgb[1]) + abs(color[2] - bg_rgb[2]);
    return distance > COLOR_DISTANCE_LIMIT;
}

static int8_t get_sextant_mask(gif_image_t *image, page_token_attr_t bg) {
    int bg_rgb[3];
    get_background_rgb(bg, bg_rgb);
    int8_t mask = 0;

    for (int row = 0; row < GLYPH_ROWS; row++) {
        for (int column = 0; column < GLYPH_COLUMNS; column++) {
            int x = image->width * (2 * column + 1) / (2 * GLYPH_COLUMNS);
            int y = image->height * (2 * row + 1) / (2 * GLYPH_ROWS);

            if (is_foreground_pixel(image, x, y, bg_rgb)) {
                mask |= 1 << (row * GLYPH_COLUMNS + column);
            }
        }
    }

    return mask;
}

static int8_t decode_mask(const char *data, size_t size, page_token_attr_t bg) {
    gif_image_t image;
    int8_t mask = GLYPH_FAILED;

    if (data && gif_decode((const uint8_t *)data, size, &image)) {
        mask = get_sextant_mask(&image, bg);
        gif_free(&image);
    }

    return mask;
}

static int8_t load_mask(uint32_t id, page_token_attr_t bg) {
    char url[GLYPH_URL_SIZE];
    snprintf(url, GLYPH_URL_SIZE, GLYPH_URL_FORMAT, id);
    char *data = NULL;
    size_t size = 0;

    if (api_fetch(url, &data, &size) != CURLE_OK) {
        return GLYPH_FAILED;
    }

    int8_t mask = decode_mask(data, size, bg);
    free(data);
    return mask;
}

static glyph_entry_t *find_entry(uint32_t id) {
    for (int i = 0; i < GLYPH_CACHE_SIZE; i++) {
        glyph_entry_t *entry = &cache[(id + i) % GLYPH_CACHE_SIZE];

        if (entry->id == id || entry->id == 0) {
            return entry;
        }
    }

    return NULL;
}

static const uint32_t quadrants[16] = {
    ' ', 0x2598, 0x259D, 0x2580, 0x2596, 0x258C, 0x259E, 0x259B,
    0x2597, 0x259A, 0x2590, 0x259C, 0x2584, 0x2599, 0x259F, 0x2588
};

static bool terminal_has_sextants(void) {
    const char *terminal = getenv("TERM_PROGRAM");
    return !terminal || strcmp(terminal, NO_SEXTANT_TERMINAL) != 0;
}

static uint32_t get_quadrant_codepoint(int8_t mask) {
    int quadrant = (mask & TOP_LEFT ? 1 : 0) |
                   (mask & TOP_RIGHT ? 2 : 0) |
                   (mask & BOTTOM_LEFT ? 4 : 0) |
                   (mask & BOTTOM_RIGHT ? 8 : 0);
    return quadrants[quadrant];
}

static uint32_t get_sextant_codepoint(int8_t mask) {
    if (mask == SEXTANT_FULL) {
        return BLOCK_FULL;
    } else if (mask == SEXTANT_LEFT) {
        return BLOCK_LEFT;
    } else if (mask == SEXTANT_RIGHT) {
        return BLOCK_RIGHT;
    }

    return SEXTANT_FIRST + mask - 1 - (mask > SEXTANT_LEFT) - (mask > SEXTANT_RIGHT);
}

static const char *encode_utf8(uint32_t codepoint) {
    if (codepoint < 0x80) {
        utf8_buf[0] = codepoint;
        utf8_buf[1] = '\0';
    } else if (codepoint < 0x10000) {
        utf8_buf[0] = 0xE0 | (codepoint >> 12);
        utf8_buf[1] = 0x80 | ((codepoint >> 6) & 0x3F);
        utf8_buf[2] = 0x80 | (codepoint & 0x3F);
        utf8_buf[3] = '\0';
    } else {
        utf8_buf[0] = 0xF0 | (codepoint >> 18);
        utf8_buf[1] = 0x80 | ((codepoint >> 12) & 0x3F);
        utf8_buf[2] = 0x80 | ((codepoint >> 6) & 0x3F);
        utf8_buf[3] = 0x80 | (codepoint & 0x3F);
        utf8_buf[4] = '\0';
    }

    return utf8_buf;
}

const char *glyphs_get(uint32_t id, page_token_attr_t bg) {
    glyph_entry_t *entry = find_entry(id);
    int8_t mask;

    if (entry && entry->id == id) {
        mask = entry->mask;
    } else {
        mask = load_mask(id, bg);

        if (entry) {
            entry->id = id;
            entry->mask = mask;
        }
    }

    if (mask == GLYPH_FAILED) {
        return NULL;
    } else if (mask == 0) {
        return " ";
    }

    if (!terminal_has_sextants()) {
        return encode_utf8(get_quadrant_codepoint(mask));
    }

    return encode_utf8(get_sextant_codepoint(mask));
}

static size_t reserve_missing_glyphs(page_t *page, page_token_t **tokens, glyph_entry_t **entries) {
    size_t count = 0;

    for (page_token_t *token = page->tokens; token && count < GLYPH_CACHE_SIZE; token = token->next) {
        if (!token->glyph) {
            continue;
        }

        glyph_entry_t *entry = find_entry(token->glyph);

        if (entry && entry->id == 0) {
            entry->id = token->glyph;
            entry->mask = GLYPH_FAILED;
            tokens[count] = token;
            entries[count] = entry;
            count++;
        }
    }

    return count;
}

void glyphs_load(page_t *page) {
    page_token_t *tokens[GLYPH_CACHE_SIZE];
    glyph_entry_t *entries[GLYPH_CACHE_SIZE];
    size_t count = reserve_missing_glyphs(page, tokens, entries);

    if (count == 0) {
        return;
    }

    char (*urls)[GLYPH_URL_SIZE] = malloc(count * GLYPH_URL_SIZE);
    const char **url_list = malloc(count * sizeof(char *));
    api_response_t *responses = malloc(count * sizeof(api_response_t));

    if (urls && url_list && responses) {
        for (size_t i = 0; i < count; i++) {
            snprintf(urls[i], GLYPH_URL_SIZE, GLYPH_URL_FORMAT, tokens[i]->glyph);
            url_list[i] = urls[i];
        }

        api_fetch_many(url_list, responses, count);

        for (size_t i = 0; i < count; i++) {
            entries[i]->mask = decode_mask(responses[i].data, responses[i].size, tokens[i]->style.bg);
            free(responses[i].data);
        }
    }

    free(urls);
    free(url_list);
    free(responses);
}
